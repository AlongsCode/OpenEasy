use crate::{client::*, mail, output};
use edk::{abi::*, host};
unsafe fn list(id: i32, slot: MDataInf, uid: bool) -> Result<()> {
    if id <= 0 && id != -1 {
        return Err(error("邮件序号无效"));
    }
    let verb = if uid { "UIDL" } else { "LIST" };
    let cmd = if id == -1 {
        verb.into()
    } else {
        format!("{verb} {id}")
    };
    let response = with(|s| s.cmd(&cmd, id == -1, if uid { 8 } else { 5 }, id))?;
    let text = String::from_utf8_lossy(&response);
    let fields: Vec<_> = text
        .lines()
        .filter_map(|s| s.split_whitespace().nth(1))
        .collect();
    let array = slot.dt_data_type & DT_IS_ARY != 0;
    if !array && fields.len() != 1 {
        return Err(error("需要数组变量"));
    }
    if slot.value.pp_ary_data.is_null() {
        return Err(error("缺少输出地址"));
    }
    if uid {
        if array {
            output::replace(
                slot.value.pp_ary_data,
                host::clone_text_array(&fields),
                true,
            )
        } else {
            let p = slot.value.pp_text;
            host::free(p.read_unaligned().cast());
            p.write_unaligned(host::clone_text(fields[0]))
        }
    } else {
        let sizes = fields
            .iter()
            .map(|n| n.parse::<i32>().map_err(error))
            .collect::<Result<Vec<_>>>()?;
        if array {
            output::replace(slot.value.pp_ary_data, host::clone_array(&sizes), false)
        } else {
            slot.value.p_int.write_unaligned(sizes[0])
        }
    }
    Ok(())
}
pub unsafe fn dispatch(op: usize, ret: *mut MDataInf, args: &[MDataInf]) {
    let mut out = MDataInf::zeroed();
    let at = |i: usize| args.get(i).copied().unwrap_or_else(MDataInf::zeroed);
    let int = |i| at(i).value.int_val;
    let strarg = |i| mail::text(at(i).value.text_ptr);
    match op {
        10 => {
            out.value.bool_val =
                run(|| connect(&strarg(0), int(1), &strarg(2), &strarg(3), int(4), int(5)))
                    .is_some() as i32
        }
        13 | 29 => out.value.bool_val = run(|| list(int(0), at(1), op == 29)).is_some() as i32,
        14 | 30 => out.value.compound_data = mail::receive(int(0), (op == 30).then(|| int(1))),
        31 => {
            CALLBACK.set(at(0).value.sub_code_adr);
            out.value.bool_val = 1
        }
        32 => {
            out.value.bool_val = run(|| {
                proxy(Proxy {
                    kind: int(0),
                    addr: strarg(1),
                    port: int(2),
                    user: strarg(3),
                    pass: strarg(4),
                })
            })
            .is_some() as i32
        }
        _ => mail::method(op, &mut out, args),
    }
    if !ret.is_null() {
        ret.write_unaligned(out)
    }
}
