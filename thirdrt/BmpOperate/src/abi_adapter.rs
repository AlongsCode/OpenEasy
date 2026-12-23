use crate::bitmap::{Bitmap, Result};
use edk::abi::{local_type, DataType, MDataInf, DT_IS_VAR, SDT_NULL};
use edk::marshal::{FromArg, IntoRet, RetMeta};
use std::ptr;

#[derive(Clone, Default)]
pub struct Dib {
    bitmap: Option<Bitmap>,
    error: &'static str,
}

impl Dib {
    pub fn empty(&self) -> bool { self.bitmap.is_none() }
    pub fn error(&self) -> &str { self.error }

    pub fn bitmap(&mut self) -> Result<&mut Bitmap> {
        self.bitmap.as_mut().ok_or("位图为空")
    }

    pub fn load(&mut self, bytes: Vec<u8>) -> Result<()> {
        self.bitmap = Some(Bitmap::parse(bytes)?);
        Ok(())
    }

    pub fn create(&mut self, width: i32, height: i32, depth: i16, color: Option<i32>) -> Result<()> {
        self.bitmap = Some(Bitmap::create(width, height, depth, color)?);
        Ok(())
    }
}

pub fn arg<'a, T: FromArg<'a>>(args: &'a [MDataInf], index: i32) -> T {
    // Generated command wrappers provide the host ABI frame. The SDK borrows its payloads.
    unsafe { T::from_arg(args.as_ptr().cast_mut(), args.len() as i32, index) }
}

fn object_slot(args: &[MDataInf], index: usize) -> Option<*mut *mut Dib> {
    let slot = *args.get(index)?;
    // The receiver is the object itself or a reference to the host's object pointer.
    // The object's first hidden field is pointer-sized on both supported architectures.
    let object = unsafe {
        if slot.dt_data_type & DT_IS_VAR != 0 {
            let slot = slot.value.pp_compound_data;
            if slot.is_null() { return None; }
            ptr::read_unaligned(slot)
        } else {
            slot.value.compound_data
        }
    };
    (!object.is_null()).then_some(object.cast())
}

fn write<T: IntoRet + RetMeta>(ret: *mut MDataInf, value: T) {
    // The SDK handles the result datatype and allocates text, blocks and arrays on the host heap.
    if let Some(out) = unsafe { ret.as_mut() } {
        *out = MDataInf::zeroed();
        out.dt_data_type = T::RET_TYPE;
        if T::CMD_FLAGS.raw() & edk::abi::CommandState::RETURN_ARRAY.raw() != 0 {
            out.dt_data_type = T::RET_TYPE | edk::abi::DT_IS_ARY;
        }
        unsafe { value.into_ret(out) };
    }
}

pub fn construct(ret: *mut MDataInf, args: &[MDataInf]) {
    write(ret, ());
    if let Some(slot) = object_slot(args, 0) {
        unsafe { ptr::write_unaligned(slot, ptr::null_mut()) };
    }
}

pub fn destroy(ret: *mut MDataInf, args: &[MDataInf]) {
    write(ret, ());
    if let Some(slot) = object_slot(args, 0) {
        unsafe {
            let current = ptr::read_unaligned(slot);
            ptr::write_unaligned(slot, ptr::null_mut());
            if !current.is_null() {
                drop(Box::from_raw(current));
            }
        }
    }
}

pub fn copy(ret: *mut MDataInf, args: &[MDataInf]) {
    write(ret, ());
    let Some(target) = object_slot(args, 0) else { return };
    unsafe {
        let source = object_slot(args, 1).map_or(ptr::null_mut(), |slot| ptr::read_unaligned(slot));
        if object_slot(args, 1) == Some(target) { return; }
        // The compiler creates the destination with a shallow copy before dispatching this hook.
        let new = source.as_ref().map_or(ptr::null_mut(), |dib| Box::into_raw(Box::new(dib.clone())));
        ptr::write_unaligned(target, new);
    }
}

pub fn with_dib<T: IntoRet + RetMeta>(
    ret: *mut MDataInf,
    args: &[MDataInf],
    failure: T,
    operation: impl FnOnce(&mut Dib) -> Result<T>,
) {
    let Some(slot) = object_slot(args, 0) else {
        write(ret, failure);
        return;
    };
    let dib = unsafe {
        let mut pointer = ptr::read_unaligned(slot);
        if pointer.is_null() {
            pointer = Box::into_raw(Box::<Dib>::default());
            ptr::write_unaligned(slot, pointer);
        }
        &mut *pointer
    };
    match operation(dib) {
        Ok(value) => {
            dib.error = "";
            write(ret, value);
        }
        Err(error) => {
            dib.error = error;
            write(ret, failure);
        }
    }
}

pub fn get_error(ret: *mut MDataInf, args: &[MDataInf]) {
    let error = unsafe {
        object_slot(args, 0).and_then(|slot| ptr::read_unaligned(slot).as_ref())
            .map_or("", Dib::error)
    };
    write(ret, error);
}

struct BitmapReturn(Option<Bitmap>);

impl RetMeta for BitmapReturn {
    const RET_TYPE: DataType = local_type(0);
}

impl IntoRet for BitmapReturn {
    unsafe fn into_ret(self, out: &mut MDataInf) {
        // The host owns the record. Its two packed hidden fields hold the Rust pointer and an i32.
        let size = std::mem::size_of::<*mut Dib>() + std::mem::size_of::<i32>();
        let record = edk::host::alloc(size);
        out.value.compound_data = record;
        if !record.is_null() {
            ptr::write_bytes(record.cast::<u8>(), 0, size);
            if let Some(bitmap) = self.0 {
                let dib = Dib { bitmap: Some(bitmap), error: "" };
                ptr::write_unaligned(record.cast::<*mut Dib>(), Box::into_raw(Box::new(dib)));
            }
        }
    }
}

pub fn with_bitmap_result(
    ret: *mut MDataInf,
    args: &[MDataInf],
    operation: impl FnOnce(&Bitmap) -> Result<Bitmap>,
) {
    with_dib(ret, args, BitmapReturn(None), |dib| {
        Ok(BitmapReturn(Some(operation(dib.bitmap()?)?)))
    });
}

pub fn copy_to(ret: *mut MDataInf, args: &[MDataInf]) {
    let left = arg::<i32>(args, 1);
    let top = arg::<i32>(args, 2);
    let width = arg::<Option<i32>>(args, 3);
    let height = arg::<Option<i32>>(args, 4);
    let to_left = arg::<i32>(args, 6);
    let to_top = arg::<i32>(args, 7);
    let transparent = arg::<Option<i32>>(args, 8);
    with_dib(ret, args, false, |dib| {
        let source = dib.bitmap()?;
        let region = source.copy_rect(
            left, top, width.unwrap_or(source.width()), height.unwrap_or(source.height()),
        )?;
        let target = match args.get(5) {
            Some(value) if value.dt_data_type != SDT_NULL => {
                let slot = object_slot(args, 5).ok_or("目的位图无效")?;
                let pointer = unsafe { ptr::read_unaligned(slot) };
                if pointer.is_null() {
                    return Err("目的位图为空");
                }
                if ptr::eq(pointer, dib) {
                    dib
                } else {
                    // The original and target DIBs have different storage. The source region
                    // was copied before borrowing either destination.
                    unsafe { &mut *pointer }
                }
            }
            _ => dib,
        };
        target.bitmap()?.paste(&region, to_left, to_top, transparent)?;
        Ok(true)
    });
}

pub fn deprecated<T: IntoRet + RetMeta>(ret: *mut MDataInf, args: &[MDataInf], failure: T) {
    with_dib(ret, args, failure, |_| Err("该 Windows 专用命令已废弃"));
}
