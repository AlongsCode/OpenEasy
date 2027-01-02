//! Chinese numeral and RMB uppercase/simplified text conversions (UTF-8).

pub fn chinese_int_to_utf8(n: i64, simplified: bool) -> String {
    const SIMP_DIG: [&str; 10] = ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
    const TRAD_DIG: [&str; 10] = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
    const SIMP_SMALL: [&str; 4] = ["", "十", "百", "千"];
    const TRAD_SMALL: [&str; 4] = ["", "拾", "佰", "仟"];
    const BIG_UNIT: [&str; 4] = ["", "万", "亿", "兆"];

    let dig = if simplified { &SIMP_DIG } else { &TRAD_DIG };
    let small = if simplified { &SIMP_SMALL } else { &TRAD_SMALL };

    if n == 0 {
        return dig[0].to_string();
    }

    let mut groups = [0i32; 4];
    let mut gcnt = 0usize;
    let mut tmp = n;
    while tmp > 0 && gcnt < 4 {
        groups[gcnt] = (tmp % 10_000) as i32;
        tmp /= 10_000;
        gcnt += 1;
    }

    let mut out = String::new();
    let mut need_zero = false;
    for g in (0..gcnt).rev() {
        let gv = groups[g];
        if gv == 0 {
            need_zero = true;
            continue;
        }
        if need_zero || (g + 1 < gcnt && gv < 1000) {
            if !out.is_empty() {
                out.push_str(dig[0]);
            }
            need_zero = false;
        }
        let d = [(gv / 1000) % 10, (gv / 100) % 10, (gv / 10) % 10, gv % 10];
        let mut zero_pending = false;
        for (i, &v) in d.iter().enumerate() {
            if v == 0 {
                if !out.is_empty() {
                    zero_pending = true;
                }
            } else {
                if zero_pending {
                    out.push_str(dig[0]);
                    zero_pending = false;
                }
                if !(simplified && g + 1 == gcnt && (10..20).contains(&gv) && i == 2 && v == 1) {
                    out.push_str(dig[v as usize]);
                }
                out.push_str(small[3 - i]);
            }
        }
        out.push_str(BIG_UNIT[g]);
    }
    out
}

pub fn num_to_chinese_text(mut val: f64, simplified: bool) -> String {
    const SIMP_DIG: [&str; 10] = ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
    const TRAD_DIG: [&str; 10] = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
    let dig = if simplified { &SIMP_DIG } else { &TRAD_DIG };

    let neg = val < 0.0;
    if neg {
        val = -val;
    }
    if !val.is_finite() || val > 9.999_999_999_999e12 {
        return "溢出".to_string();
    }
    if val == 0.0 {
        return dig[0].to_string();
    }

    let ip = val.trunc();
    let mut frac = (val - ip) * 100.0;
    let frac_ip = (frac + 1e-12).trunc();
    if (frac + 1e-12) - frac_ip >= 0.5 {
        frac += 1.0;
    }

    let mut n_int = ip as i64;
    let mut n_frac = frac as i32;
    if n_frac >= 100 {
        n_int += 1;
        n_frac -= 100;
    }

    let mut out = String::new();
    if neg {
        out.push('负');
    }
    out.push_str(&chinese_int_to_utf8(n_int, simplified));
    if n_frac != 0 {
        out.push('点');
        let d1 = (n_frac / 10) as usize;
        let d2 = (n_frac % 10) as usize;
        out.push_str(dig[d1]);
        if d2 != 0 {
            out.push_str(dig[d2]);
        }
    }
    out
}

pub fn num_to_rmb_text(mut val: f64, simplified: bool) -> String {
    const SIMP_DIG: [&str; 10] = ["零", "一", "二", "三", "四", "五", "六", "七", "八", "九"];
    const TRAD_DIG: [&str; 10] = ["零", "壹", "贰", "叁", "肆", "伍", "陆", "柒", "捌", "玖"];
    let dig = if simplified { &SIMP_DIG } else { &TRAD_DIG };

    let neg = val < 0.0;
    if neg {
        val = -val;
    }
    if !val.is_finite() {
        return "溢出".to_string();
    }

    let scaled = val * 100.0 + 1e-12;
    let mut ip = scaled.trunc();
    if scaled - ip >= 0.5 {
        ip += 1.0;
    }
    if ip > 9.999_999_999_999_99e14 {
        return "溢出".to_string();
    }

    let total_fen = ip as i64;
    if total_fen == 0 {
        return format!("{}元整", dig[0]);
    }

    let yuan = total_fen / 100;
    let jiao = ((total_fen / 10) % 10) as usize;
    let fen = (total_fen % 10) as usize;

    let mut out = String::new();
    if neg {
        out.push('负');
    }
    if yuan > 0 {
        out.push_str(&chinese_int_to_utf8(yuan, simplified));
        out.push('元');
    }
    if jiao == 0 && fen == 0 {
        out.push('整');
    } else if jiao == 0 && fen > 0 {
        if yuan > 0 {
            out.push_str(dig[0]);
        }
        out.push_str(dig[fen]);
        out.push('分');
    } else if jiao > 0 && fen == 0 {
        out.push_str(dig[jiao]);
        out.push_str("角整");
    } else {
        out.push_str(dig[jiao]);
        out.push('角');
        out.push_str(dig[fen]);
        out.push('分');
    }
    out
}
