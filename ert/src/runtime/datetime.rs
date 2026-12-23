//! Matches `krnln_next/include/krnln_datetime.hpp` byte-for-byte with zero CRT TZ quirks.

use crate::runtime::value::{process_double, to_halfwidth};

pub const MIN_OLE_DATE: f64 = -657_434.0; // 0100-01-01 00:00:00
const OLE_EPOCH_UNIX_DAYS: i64 = -25_569; // days between 1899-12-30 and 1970-01-01

#[derive(Copy, Clone, Debug, Default, PartialEq, Eq)]
pub struct DateParts {
    pub year: i32,
    pub month: i32,
    pub day: i32,
    pub hour: i32,
    pub minute: i32,
    pub second: i32,
    /// `1 = Sunday .. 7 = Saturday` (exact Easy Language convention).
    pub weekday: i32,
    /// `1 .. 366`.
    pub day_of_year: i32,
}

#[inline]
pub const fn is_leap_year(y: i32) -> bool {
    (y % 4 == 0) && ((y % 100 != 0) || (y % 400 == 0))
}

#[inline]
pub const fn days_in_month(y: i32, m: i32) -> i32 {
    const DAYS: [i32; 12] = [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31];
    if m < 1 || m > 12 {
        return 0;
    }
    if m == 2 && is_leap_year(y) {
        29
    } else {
        DAYS[(m - 1) as usize]
    }
}

/// Howard Hinnant civil `(y, m, d)` -> days since `1970-01-01`.
#[inline]
pub const fn days_from_civil(mut y: i32, m: i32, d: i32) -> i64 {
    if m <= 2 {
        y -= 1;
    }
    let y64 = y as i64;
    let era = if y64 >= 0 { y64 } else { y64 - 399 } / 400;
    let yoe = (y64 - era * 400) as u64;
    let mp = (m + if m > 2 { -3 } else { 9 }) as u64;
    let doy = (153 * mp + 2) / 5 + (d as u64) - 1;
    let doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    era * 146_097 + (doe as i64) - 719_468
}

/// Howard Hinnant days since `1970-01-01` -> civil `(y, m, d)`.
#[inline]
pub const fn civil_from_days(mut z: i64) -> (i32, i32, i32) {
    z += 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = (z - era * 146_097) as u64;
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let mut y = (yoe as i64) + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let d = (doy - (153 * mp + 2) / 5 + 1) as i32;
    let m = (mp as i32) + if mp < 10 { 3 } else { -9 };
    if m <= 2 {
        y += 1;
    }
    (y as i32, m, d)
}

#[inline]
pub fn ymd_hms_to_date(
    mut y: i32,
    mut m: i32,
    mut d: i32,
    mut h: i32,
    mut min: i32,
    mut s: i32,
) -> f64 {
    y = y.clamp(100, 9999);
    m = m.clamp(1, 12);
    let dim = days_in_month(y, m);
    d = d.clamp(1, dim);
    h = h.clamp(0, 23);
    min = min.clamp(0, 59);
    s = s.clamp(0, 59);

    let ole_days = days_from_civil(y, m, d) - OLE_EPOCH_UNIX_DAYS;
    let frac = ((h as f64) * 3600.0 + (min as f64) * 60.0 + (s as f64)) / 86_400.0;
    if ole_days < 0 {
        (ole_days as f64) - frac
    } else {
        (ole_days as f64) + frac
    }
}

#[inline]
pub fn ole_to_linear(ole: f64) -> f64 {
    if ole >= 0.0 {
        return ole;
    }
    let whole = ole.ceil();
    let frac = whole - ole;
    whole + frac
}

#[inline]
pub fn linear_to_ole(lin: f64) -> f64 {
    if lin >= 0.0 {
        return lin;
    }
    let whole = lin.floor();
    let frac = lin - whole;
    whole - frac
}

pub fn date_to_ymd_hms(mut ole: f64) -> DateParts {
    if !ole.is_finite() || !(-657_434.999_999..=2_958_465.999_999).contains(&ole) {
        ole = MIN_OLE_DATE;
    }
    let lin = ole_to_linear(ole);
    let total_sec = (lin * 86_400.0).round() as i64;
    let mut ole_days = total_sec / 86_400;
    let mut rem_sec = total_sec % 86_400;
    if rem_sec < 0 {
        rem_sec += 86_400;
        ole_days -= 1;
    }

    let unix_days = ole_days + OLE_EPOCH_UNIX_DAYS;
    let (year, month, day) = civil_from_days(unix_days);
    let hour = (rem_sec / 3600) as i32;
    let minute = ((rem_sec % 3600) / 60) as i32;
    let second = (rem_sec % 60) as i32;

    let mut w = ((unix_days + 4) % 7) as i32;
    if w < 0 {
        w += 7;
    }
    let weekday = w + 1;
    let jan1 = days_from_civil(year, 1, 1);
    let day_of_year = (unix_days - jan1 + 1) as i32;

    DateParts {
        year,
        month,
        day,
        hour,
        minute,
        second,
        weekday,
        day_of_year,
    }
}

#[inline]
pub fn weekday(ole: f64) -> i32 {
    date_to_ymd_hms(ole).weekday
}

/// Exact Easy Language `取时间部分` (`1..=10`).
pub fn get_time_part(ole: f64, part: i32) -> i32 {
    let p = date_to_ymd_hms(ole);
    match part {
        1 => p.year,
        2 => (p.month - 1) / 3 + 1,
        3 => p.month,
        4 => {
            let jan1 = date_to_ymd_hms(ymd_hms_to_date(p.year, 1, 1, 0, 0, 0));
            (p.day_of_year + jan1.weekday - 2) / 7 + 1
        }
        5 => p.day,
        6 => p.hour,
        7 => p.minute,
        8 => p.second,
        9 => p.weekday,
        10 => p.day_of_year,
        _ => 0,
    }
}

/// Exact Easy Language `增减时间` (`1=年 2=季 3=月 4=周 5=日 6=时 7=分 8=秒`).
pub fn time_add(ole: f64, unit: i32, delta: i32) -> f64 {
    let p = date_to_ymd_hms(ole);
    let lin = ole_to_linear(ole);
    match unit {
        1 => ymd_hms_to_date(p.year + delta, p.month, p.day, p.hour, p.minute, p.second),
        2 | 3 => {
            let add_m = if unit == 2 {
                (delta as i64) * 3
            } else {
                delta as i64
            };
            let total = (p.year as i64) * 12 + ((p.month - 1) as i64) + add_m;
            let mut q = total / 12;
            let mut r = total % 12;
            if r < 0 {
                r += 12;
                q -= 1;
            }
            ymd_hms_to_date(q as i32, (r + 1) as i32, p.day, p.hour, p.minute, p.second)
        }
        4 => linear_to_ole(lin + (delta as f64) * 7.0),
        5 => linear_to_ole(lin + (delta as f64)),
        6 => linear_to_ole(lin + (delta as f64) / 24.0),
        7 => linear_to_ole(lin + (delta as f64) / 1440.0),
        8 => linear_to_ole(lin + (delta as f64) / 86_400.0),
        _ => ole,
    }
}

/// Exact Easy Language `取时间间隔` (`ole1 - ole2`).
pub fn time_diff(ole1: f64, ole2: f64, unit: i32) -> f64 {
    let p1 = date_to_ymd_hms(ole1);
    let p2 = date_to_ymd_hms(ole2);
    let diff_days = ole_to_linear(ole1) - ole_to_linear(ole2);
    match unit {
        1 => (p1.year - p2.year) as f64,
        2 => ((p1.year - p2.year) * 4 + ((p1.month - 1) / 3 - (p2.month - 1) / 3)) as f64,
        3 => ((p1.year - p2.year) * 12 + (p1.month - p2.month)) as f64,
        4 => {
            let d1 = days_from_civil(p1.year, p1.month, p1.day) - OLE_EPOCH_UNIX_DAYS;
            let d2 = days_from_civil(p2.year, p2.month, p2.day) - OLE_EPOCH_UNIX_DAYS;
            let w1 = if d1 > 0 { (d1 + 6) / 7 } else { d1 / 7 };
            let w2 = if d2 > 0 { (d2 + 6) / 7 } else { d2 / 7 };
            (w1 - w2) as f64
        }
        5 => process_double(diff_days).floor(),
        6 => process_double(diff_days * 24.0).floor(),
        7 => process_double(diff_days * 1440.0).floor(),
        8 => process_double(diff_days * 86_400.0).floor(),
        _ => 0.0,
    }
}

/// Formats OLE DATE to exact Easy Language UTF-8 string.
/// `part = 1`: full (omitting trailing zero time parts), `2`: date only, `3`: time only.
pub fn format_datetime_utf8(ole: f64, part: i32) -> String {
    let p = date_to_ymd_hms(ole);
    match part {
        2 => format!("{}年{}月{}日", p.year, p.month, p.day),
        3 => format!("{}时{}分{}秒", p.hour, p.minute, p.second),
        _ => {
            if p.second != 0 {
                format!(
                    "{}年{}月{}日{}时{}分{}秒",
                    p.year, p.month, p.day, p.hour, p.minute, p.second
                )
            } else if p.minute != 0 {
                format!("{}年{}月{}日{}时{}分", p.year, p.month, p.day, p.hour, p.minute)
            } else if p.hour != 0 {
                format!("{}年{}月{}日{}时", p.year, p.month, p.day, p.hour)
            } else {
                format!("{}年{}月{}日", p.year, p.month, p.day)
            }
        }
    }
}

/// Parses Easy Language UTF-8 date/time string (`YYYY年M月D日H时M分S秒`, `YYYY-MM-DD HH:MM:SS`,
/// `YYYY/M/D`, compact `YYYYMMDD[HHMMSS]`, fullwidth digits).
pub fn parse_datetime_utf8(s: &str) -> Option<f64> {
    if s.is_empty() {
        return None;
    }
    let norm = to_halfwidth(s);
    let bytes = norm.as_bytes();
    let mut nums = [0i32; 6];
    let mut count = 0usize;
    let mut i = 0usize;

    while i < bytes.len() && count < 6 {
        while i < bytes.len() && !bytes[i].is_ascii_digit() {
            i += 1;
        }
        if i >= bytes.len() {
            break;
        }
        let start = i;
        let mut val: i32 = 0;
        while i < bytes.len() && bytes[i].is_ascii_digit() {
            val = val.saturating_mul(10).saturating_add((bytes[i] - b'0') as i32);
            i += 1;
        }
        let digits = i - start;
        if count == 0 && (8..=14).contains(&digits) {
            let sub = |off: usize, len: usize| -> i32 {
                let mut v = 0i32;
                for k in 0..len {
                    if start + off + k < i {
                        v = v * 10 + (bytes[start + off + k] - b'0') as i32;
                    }
                }
                v
            };
            nums[0] = sub(0, 4);
            nums[1] = sub(4, 2);
            nums[2] = sub(6, 2);
            count = 3;
            if digits >= 10 {
                nums[3] = sub(8, 2);
                count = 4;
            }
            if digits >= 12 {
                nums[4] = sub(10, 2);
                count = 5;
            }
            if digits >= 14 {
                nums[5] = sub(12, 2);
                count = 6;
            }
            break;
        }
        nums[count] = val;
        count += 1;
    }

    if count < 3 {
        return None;
    }
    let (y, m, d) = (nums[0], nums[1], nums[2]);
    let h = if count >= 4 { nums[3] } else { 0 };
    let min = if count >= 5 { nums[4] } else { 0 };
    let sec = if count >= 6 { nums[5] } else { 0 };
    if !(100..=9999).contains(&y) || !(1..=12).contains(&m) || d < 1 || d > days_in_month(y, m) {
        return None;
    }
    if !(0..=23).contains(&h) || !(0..=59).contains(&min) || !(0..=59).contains(&sec) {
        return None;
    }
    Some(ymd_hms_to_date(y, m, d, h, min, sec))
}

#[cfg(windows)]
mod win_time {
    use super::*;

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    struct SystemTimeWin {
        year: u16,
        month: u16,
        day_of_week: u16,
        day: u16,
        hour: u16,
        minute: u16,
        second: u16,
        milliseconds: u16,
    }

    #[repr(C)]
    #[derive(Copy, Clone, Default)]
    struct FileTimeWin {
        low: u32,
        high: u32,
    }

    extern "system" {
        fn GetLocalTime(lp: *mut SystemTimeWin);
        fn SetLocalTime(lp: *const SystemTimeWin) -> i32;
        fn FileTimeToLocalFileTime(src: *const FileTimeWin, dst: *mut FileTimeWin) -> i32;
        fn FileTimeToSystemTime(ft: *const FileTimeWin, st: *mut SystemTimeWin) -> i32;
    }

    pub fn now_local() -> f64 {
        let mut st = SystemTimeWin::default();
        unsafe { GetLocalTime(&mut st) };
        ymd_hms_to_date(
            st.year as i32,
            st.month as i32,
            st.day as i32,
            st.hour as i32,
            st.minute as i32,
            st.second as i32,
        )
    }

    pub fn set_local_time(ole: f64) -> bool {
        let p = date_to_ymd_hms(ole);
        let st = SystemTimeWin {
            year: p.year as u16,
            month: p.month as u16,
            day_of_week: (p.weekday - 1) as u16,
            day: p.day as u16,
            hour: p.hour as u16,
            minute: p.minute as u16,
            second: p.second as u16,
            milliseconds: 0,
        };
        unsafe { SetLocalTime(&st) != 0 }
    }

    pub fn from_unix_secs_local(unix_secs: i64) -> f64 {
        // Windows FILETIME epoch = 1601-01-01, offset from Unix epoch = 11644473600 seconds
        let ft_100ns = (unix_secs.saturating_add(11_644_473_600)).saturating_mul(10_000_000) as u64;
        let utc_ft = FileTimeWin {
            low: ft_100ns as u32,
            high: (ft_100ns >> 32) as u32,
        };
        let mut local_ft = FileTimeWin::default();
        let mut st = SystemTimeWin::default();
        unsafe {
            if FileTimeToLocalFileTime(&utc_ft, &mut local_ft) == 0 {
                return MIN_OLE_DATE;
            }
            if FileTimeToSystemTime(&local_ft, &mut st) == 0 {
                return MIN_OLE_DATE;
            }
        }
        ymd_hms_to_date(
            st.year as i32,
            st.month as i32,
            st.day as i32,
            st.hour as i32,
            st.minute as i32,
            st.second as i32,
        )
    }
}

pub fn now_local() -> f64 {
    #[cfg(windows)]
    {
        win_time::now_local()
    }
    #[cfg(not(windows))]
    {
        from_system_time_local(std::time::SystemTime::now())
    }
}

pub fn set_local_time(ole: f64) -> bool {
    #[cfg(windows)]
    {
        win_time::set_local_time(ole)
    }
    #[cfg(target_os = "linux")]
    {
        if !ole.is_finite() || !(MIN_OLE_DATE..2_958_466.0).contains(&ole) {
            return false;
        }
        let p = date_to_ymd_hms(ole);
        let mut local: libc::tm = unsafe { std::mem::zeroed() };
        local.tm_year = p.year - 1900;
        local.tm_mon = p.month - 1;
        local.tm_mday = p.day;
        local.tm_hour = p.hour;
        local.tm_min = p.minute;
        local.tm_sec = p.second;
        local.tm_isdst = -1;
        let seconds = unsafe { libc::mktime(&mut local) };
        if seconds < 0 || local.tm_hour != p.hour || local.tm_min != p.minute
            || local.tm_mday != p.day || local.tm_mon != p.month - 1 || local.tm_year != p.year - 1900
        {
            return false;
        }
        let ts = libc::timespec { tv_sec: seconds, tv_nsec: 0 };
        unsafe { libc::clock_settime(libc::CLOCK_REALTIME, &ts) == 0 }
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = ole;
        false
    }
}

pub fn from_system_time_local(st: std::time::SystemTime) -> f64 {
    let seconds = match st.duration_since(std::time::UNIX_EPOCH) {
        Ok(d) => i128::from(d.as_secs()),
        Err(e) => {
            let d = e.duration();
            -i128::from(d.as_secs()) - i128::from(d.subsec_nanos() != 0)
        }
    };
    let Ok(unix_secs) = i64::try_from(seconds) else {
        return MIN_OLE_DATE;
    };
    #[cfg(windows)]
    {
        win_time::from_unix_secs_local(unix_secs)
    }
    #[cfg(unix)]
    {
        extern "C" {
            fn oe_runtime_local_time_parts(seconds: i64, parts: *mut i32) -> i32;
        }
        let mut parts = [0; 6];
        if unsafe { oe_runtime_local_time_parts(unix_secs, parts.as_mut_ptr()) } == 0 {
            return MIN_OLE_DATE;
        }
        let [year, month, day, hour, minute, second] = parts;
        ymd_hms_to_date(year, month, day, hour, minute, second)
    }
    #[cfg(not(any(unix, windows)))]
    {
        linear_to_ole((unix_secs as f64) / 86_400.0 - (OLE_EPOCH_UNIX_DAYS as f64))
    }
}

#[cfg(all(test, unix))]
#[test]
fn local_time_observes_dst_and_pre_epoch_fraction() {
    use std::time::{Duration, UNIX_EPOCH};

    // The time zone belongs to the child so other tests can run in parallel.
    const CHILD: &str = "KRN_TEST_LOCAL_TIME";
    if std::env::var_os(CHILD).is_none() {
        let status = std::process::Command::new(std::env::current_exe().unwrap())
            .args(["--exact", "runtime::datetime::local_time_observes_dst_and_pre_epoch_fraction"])
            .env(CHILD, "1").env("TZ", "EST5EDT,M3.2.0/2,M11.1.0/2").status().unwrap();
        assert!(status.success());
        return;
    }
    assert_eq!(from_system_time_local(UNIX_EPOCH - Duration::from_millis(1)),
               ymd_hms_to_date(1969, 12, 31, 18, 59, 59));
    let july = UNIX_EPOCH + Duration::from_secs(days_from_civil(2024, 7, 1) as u64 * 86_400);
    assert_eq!(from_system_time_local(july), ymd_hms_to_date(2024, 6, 30, 20, 0, 0));
}
