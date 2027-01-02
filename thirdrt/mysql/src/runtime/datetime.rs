//! Easy Language / OLE Automation `DATE` (`f64`) conversion and MySQL datetime formatting.

pub(super) const MIN_OLE_DATE: f64 = -657434.0;
const MAX_OLE_DATE: f64 = 2958465.0;

const CUM_MONTH_DAYS: [i32; 13] = [0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365];

fn is_leap_year(year: i32) -> bool {
    (year % 4 == 0) && (year % 100 != 0 || year % 400 == 0)
}

/// Converts `(year, month, day, hour, minute, second)` into OLE Automation `DATE` (`f64`),
/// matching `DateFromTime` in original `mysql.cpp`.
pub fn date_from_ymd_hms(
    year: i32,
    month: i32,
    day: i32,
    hour: i32,
    minute: i32,
    second: i32,
) -> Option<f64> {
    if !(0..=9999).contains(&year) || !(1..=12).contains(&month) {
        return None;
    }
    let leap = is_leap_year(year);
    let max_day = CUM_MONTH_DAYS[month as usize]
        - CUM_MONTH_DAYS[(month - 1) as usize]
        + if leap && month == 2 { 1 } else { 0 };
    if day < 1
        || day > max_day
        || !(0..=23).contains(&hour)
        || !(0..=59).contains(&minute)
        || !(0..=59).contains(&second)
    {
        return None;
    }

    let mut total_days = year * 365 + year / 4 - year / 100 + year / 400
        + CUM_MONTH_DAYS[(month - 1) as usize]
        + day;
    if leap && month <= 2 {
        total_days -= 1;
    }
    let date_part = total_days - 693959;
    let mut time_part = ((hour * 3600 + minute * 60 + second) as f64) / 86400.0;
    if date_part < 0 {
        time_part = -time_part;
    }
    Some(date_part as f64 + time_part)
}

/// Converts OLE Automation `DATE` (`f64`) into `(year, month, day, hour, minute, second)`,
/// matching `TimeFromDate` in original `mysql.cpp`.
pub fn ymd_hms_from_date(date: f64) -> Option<(i32, i32, i32, i32, i32, i32)> {
    if !date.is_finite() || !(MIN_OLE_DATE..=MAX_OLE_DATE).contains(&date) {
        return None;
    }
    let half_sec = 0.5 / 86400.0;
    let adjusted = if date <= 0.0 {
        date - half_sec
    } else {
        date + half_sec
    };
    let abs_adj = adjusted.abs();
    let days_abs = (adjusted as i64) + 693959;
    let secs_in_day = ((abs_adj - abs_adj.floor()) * 86400.0) as i32;

    let mut is_4_year_leap = true;
    let n400_years = (days_abs / 146097) as i32;
    let mut rem = (days_abs % 146097) as i32;
    let n400_centuries = (rem - 1) / 36524;
    let n4_years;
    let n4_day;
    let n4_year;
    if n400_centuries != 0 {
        let century_rem = (rem - 1) % 36524;
        rem = century_rem + 1;
        n4_years = rem / 1461;
        if n4_years == 0 {
            is_4_year_leap = false;
            n4_year = century_rem / 365;
            n4_day = century_rem % 365;
        } else {
            let r4 = rem % 1461;
            n4_year = (r4 - 1) / 365;
            n4_day = if n4_year != 0 { (r4 - 1) % 365 } else { r4 };
        }
    } else {
        n4_years = rem / 1461;
        let r4 = rem % 1461;
        n4_year = (r4 - 1) / 365;
        n4_day = if n4_year != 0 { (r4 - 1) % 365 } else { r4 };
    }

    let year = n400_years * 400 + n400_centuries * 100 + n4_years * 4 + n4_year;
    let (month, day) = if n4_year == 0 && is_4_year_leap {
        if n4_day == 59 {
            (2, 29)
        } else {
            let doy = if n4_day >= 60 { n4_day } else { n4_day + 1 };
            let mut m = (doy >> 5) + 1;
            while m < 12 && doy > CUM_MONTH_DAYS[m as usize] {
                m += 1;
            }
            (m, doy - CUM_MONTH_DAYS[(m - 1) as usize])
        }
    } else {
        let doy = n4_day + 1;
        let mut m = (doy >> 5) + 1;
        while m < 12 && doy > CUM_MONTH_DAYS[m as usize] {
            m += 1;
        }
        (m, doy - CUM_MONTH_DAYS[(m - 1) as usize])
    };

    let hour = (secs_in_day / 3600).clamp(0, 23);
    let minute = ((secs_in_day / 60) % 60).clamp(0, 59);
    let second = (secs_in_day % 60).clamp(0, 59);
    Some((year, month, day, hour, minute, second))
}

/// Parses a MySQL DATETIME/TIMESTAMP/DATE/TIME/YEAR text value into OLE `DATE`.
pub fn parse_mysql_date_field(col_type: u8, text: &str) -> Option<f64> {
    let trimmed = text.trim();
    match col_type {
        7 | 12 | 17 | 18 => {
            // TIMESTAMP / DATETIME: "YYYY-MM-DD HH:MM:SS[.fff]" or legacy "YYYYMMDDHHMMSS"
            if trimmed.contains('-') {
                parse_ymd_hms_str(trimmed)
            } else if trimmed.len() >= 14 && trimmed.bytes().all(|b| b.is_ascii_digit()) {
                let y = trimmed[0..4].parse().ok()?;
                let m = trimmed[4..6].parse().ok()?;
                let d = trimmed[6..8].parse().ok()?;
                let hh = trimmed[8..10].parse().ok()?;
                let mm = trimmed[10..12].parse().ok()?;
                let ss = trimmed[12..14].parse().ok()?;
                Some(date_from_ymd_hms(y, m, d, hh, mm, ss).unwrap_or(MIN_OLE_DATE))
            } else {
                Some(0.0)
            }
        }
        10 | 14 => {
            // DATE: "YYYY-MM-DD"
            let full = format!("{trimmed} 0:0:0");
            parse_ymd_hms_str(&full)
        }
        11 | 19 => {
            // TIME: "HH:MM:SS[.fff]" -> "2000-1-1 HH:MM:SS"
            let full = format!("2000-1-1 {trimmed}");
            parse_ymd_hms_str(&full)
        }
        13 => {
            // YEAR: "YYYY" -> "YYYY-1-1 0:0:0"
            let y_part = trimmed.get(..4).unwrap_or(trimmed);
            let full = format!("{y_part}-1-1 0:0:0");
            parse_ymd_hms_str(&full)
        }
        _ => None,
    }
}

fn parse_ymd_hms_str(s: &str) -> Option<f64> {
    let (date_s, time_s) = s.split_once(' ').unwrap_or((s, "0:0:0"));
    let mut dp = date_s.split('-');
    let y: i32 = dp.next()?.parse().ok()?;
    let m: i32 = dp.next()?.parse().ok()?;
    let d: i32 = dp.next()?.parse().ok()?;
    let time_no_frac = time_s.split('.').next().unwrap_or(time_s);
    let mut tp = time_no_frac.split(':');
    let hh: i32 = tp.next().and_then(|v| v.parse().ok()).unwrap_or(0);
    let mm: i32 = tp.next().and_then(|v| v.parse().ok()).unwrap_or(0);
    let ss: i32 = tp.next().and_then(|v| v.parse().ok()).unwrap_or(0);
    Some(date_from_ymd_hms(y, m, d, hh, mm, ss).unwrap_or(MIN_OLE_DATE))
}

pub fn format_mysql_datetime(date: f64, kind: i32) -> String {
    let Some((y, m, d, hh, mm, ss)) = ymd_hms_from_date(date) else {
        return String::new();
    };
    match kind {
        10 => format!("{y}-{m}-{d}"),
        11 => format!("{hh}:{mm}:{ss}"),
        12 => format!("{y}-{m}-{d} {hh}:{mm}:{ss}"),
        13 => format!("{y}"),
        _ => String::new(),
    }
}
