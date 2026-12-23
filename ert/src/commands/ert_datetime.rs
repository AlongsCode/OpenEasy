use crate::runtime::{datetime, value};
use edk::abi::*;
use super::OS_WL;

edk::edk_raw_cmd! {
    const_name: FN_TO_TIME, entry_name: fn_to_time, name: "到时间", eg: "ToTime",
    explain: "将指定文本转换为时间并返回。如果给定文本不符合书写格式要求或者时间值错误导致不能进行转换，将返回100年1月1日。如果给定参数本身就是时间数据，将直接返回该时间",
    category: 12, state: OS_WL, ret: SDT_DATE_TIME, symbol: "krnln_fnToTime",
    args: [edk::edk_arg!("欲转换的文本", SDT_ALL, ArgState::NONE, "文本内容应按以下格式之一提供，年份后的时间部分可以省略：\r\n  1、1973年11月15日12时30分25秒\r\n  2、1973/11/15 12:30:25\r\n  3、1973/11/15/12/30/25\r\n  4、1973/11/15/12:30:25\r\n  5、1973-11-15-12-30-25\r\n  6、1973-11-15-12:30:25\r\n  7、1973.11.15 12:30:25\r\n  8、19731115123025\r\n")],
    body: |ret, args| {
    let Some(slot) = value::arg_at(args, 0) else {
            value::write_date(ret, datetime::MIN_OLE_DATE);
            return;
        };
        let date = unsafe {
            match slot.dt_data_type {
                SDT_DATE_TIME => slot.value.date_val,
                SDT_TEXT => {
                    datetime::parse_datetime_utf8(value::read_text(&slot))
                        .unwrap_or(datetime::MIN_OLE_DATE)
                }
                _ => datetime::MIN_OLE_DATE,
            }
        };
        value::write_date(ret, date);
    },
}

#[edk::edk_cmd(
    name = "增减时间", eg = "TimeChg", category = 12, state = OS_WL, symbol = "krnln_fnTimeAdd", const_name = FN_TIME_ADD,
    explain = "返回一个时间，这一时间被加上或减去了一段间隔。如果改变后的时间无效，将自动靠近最近的有效时间"
)]
pub fn fn_time_add(
    #[arg(name = "时间")] arg1: edk::DateTime,
    #[arg(name = "被增加部分", explain = "参数值指定增加或减少时间的哪一部分，可以为以下常量： 1、#年份； 2、#季度； 3、#月份； 4、#周； 5、#日； 6、#小时； 7、#分钟； 8、#秒")] arg2: i32,
    #[arg(name = "增加值", explain = "相对于被增加部分的增加或减少数值")] arg3: i32,
) -> edk::DateTime {
    edk::DateTime(crate::runtime::datetime::time_add(arg1.0, arg2, arg3))
}

#[edk::edk_cmd(
    name = "取时间间隔", eg = "TimeDiff", category = 12, state = OS_WL, symbol = "krnln_fnTimeDiff", const_name = FN_TIME_DIFF,
    explain = "返回一个数值，表示“时间1”减去“时间2”之后的间隔数目。注意：每个星期以星期天为第一天"
)]
pub fn fn_time_diff(
    #[arg(name = "时间1")] arg1: edk::DateTime,
    #[arg(name = "时间2")] arg2: edk::DateTime,
    #[arg(name = "取间隔部分", explain = "参数值指定取时间间隔的单位，可以为以下常量： 1、#年份； 2、#季度； 3、#月份； 4、#周； 5、#日； 6、#小时； 7、#分钟； 8、#秒")] arg3: i32,
) -> f64 {
    crate::runtime::datetime::time_diff(arg1.0, arg2.0, arg3)
}

#[edk::edk_cmd(
    name = "取某月天数", eg = "GetDaysOfSpecMonth", category = 12, state = OS_WL, symbol = "krnln_fnGetDaysOfSpecMonth", const_name = FN_GET_DAYS_OF_SPEC_MONTH,
    explain = "返回指定月份所包含的天数。如果给定的月份无效，返回0"
)]
pub fn fn_get_days_of_spec_month(
    #[arg(name = "年份", explain = "任意公历（格里高利历）年份，不限 100 到 9999")] arg1: i32,
    #[arg(name = "月份", explain = "参数值从 1 到 12")] arg2: i32,
) -> i32 {
    crate::runtime::datetime::days_in_month(arg1, arg2)
}

#[edk::edk_cmd(
    name = "时间到文本", eg = "TimeToText", category = 12, state = OS_WL, symbol = "krnln_fnTimeToText", const_name = FN_TIME_TO_TEXT,
    explain = "将指定时间转换为文本并返回"
)]
pub fn fn_time_to_text(
    #[arg(name = "欲转换到文本的时间")] arg1: edk::DateTime,
    #[arg(name = "转换部分", explain = "参数值可以为以下常量： 1、#全部转换； 2、#日期部分； 3、#时间部分。如果省略了本参数，默认为“#全部转换”")] arg2: Option<i32>,
) -> String {
    crate::runtime::datetime::format_datetime_utf8(arg1.0, arg2.unwrap_or(1))
}

#[edk::edk_cmd(
    name = "取时间部分", eg = "TimePart", category = 12, state = OS_WL, symbol = "krnln_fnTimePart", const_name = FN_TIME_PART,
    explain = "返回一个包含已知时间指定部分的整数"
)]
pub fn fn_time_part(
    #[arg(name = "欲取其部分的时间")] arg1: edk::DateTime,
    #[arg(name = "欲取的时间部分", explain = "参数值可以为以下常量： 1、#年份； 2、#季度； 3、#月份； 4、#自年首周数； 5、#日； 6、#小时； 7、#分钟； 8、#秒； 9、#星期几； 10、#自年首天数。其中：自年首周数、自年首天数均从 1 开始")] arg2: i32,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, arg2)
}

#[edk::edk_cmd(
    name = "取年份", eg = "year", category = 12, state = OS_WL, symbol = "krnln_fnYear", const_name = FN_YEAR,
    explain = "返回一个值为 100 到 9999 之间的整数，表示指定时间中的年份"
)]
pub fn fn_year(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 1)
}

#[edk::edk_cmd(
    name = "取月份", eg = "month", category = 12, state = OS_WL, symbol = "krnln_fnMonth", const_name = FN_MONTH,
    explain = "返回一个值为 1 到 12 之间的整数，表示指定时间中的月份"
)]
pub fn fn_month(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 3)
}

#[edk::edk_cmd(
    name = "取日", eg = "day", category = 12, state = OS_WL, symbol = "krnln_fnDay", const_name = FN_DAY,
    explain = "返回一个值为 1 到 31 之间的整数，表示一个月中的某一日"
)]
pub fn fn_day(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 5)
}

#[edk::edk_cmd(
    name = "取星期几", eg = "WeekDay", category = 12, state = OS_WL, symbol = "krnln_fnWeekDay", const_name = FN_WEEK_DAY,
    explain = "返回一个值为 1 到 7 之间的整数，表示一个星期中的某一日。星期日为 1，星期一为 2，依此类推"
)]
pub fn fn_week_day(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 9)
}

#[edk::edk_cmd(
    name = "取小时", eg = "hour", category = 12, state = OS_WL, symbol = "krnln_fnHour", const_name = FN_HOUR,
    explain = "返回一个值为 0 到 23 之间的整数，表示一天中的某一小时"
)]
pub fn fn_hour(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 6)
}

#[edk::edk_cmd(
    name = "取分钟", eg = "minute", category = 12, state = OS_WL, symbol = "krnln_fnMinute", const_name = FN_MINUTE,
    explain = "返回一个值为 0 到 59 之间的整数，表示一小时中的某一分钟"
)]
pub fn fn_minute(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 7)
}

#[edk::edk_cmd(
    name = "取秒", eg = "second", category = 12, state = OS_WL, symbol = "krnln_fnSecond", const_name = FN_SECOND,
    explain = "返回一个值为 0 到 59 之间的整数，表示一分钟中的某一秒"
)]
pub fn fn_second(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> i32 {
    crate::runtime::datetime::get_time_part(arg1.0, 8)
}

#[edk::edk_cmd(
    name = "指定时间", eg = "GetSpecTime", category = 12, state = OS_WL, symbol = "krnln_fnTimeSerial", const_name = FN_TIME_SERIAL,
    explain = "返回包含指定年、月、日、小时、分、秒的时间。如果指定了无效时间，将自动使用最相近的有效时间代替"
)]
pub fn fn_time_serial(
    #[arg(name = "年")] arg1: i32,
    #[arg(name = "月", explain = "如果本参数被省略，默认为 1 月")] arg2: Option<i32>,
    #[arg(name = "日", explain = "如果本参数被省略，默认为 1 日")] arg3: Option<i32>,
    #[arg(name = "小时", explain = "如果本参数被省略，默认为 0 时")] arg4: Option<i32>,
    #[arg(name = "分钟", explain = "如果本参数被省略，默认为 0 分钟")] arg5: Option<i32>,
    #[arg(name = "秒", explain = "如果本参数被省略，默认为 0 秒")] arg6: Option<i32>,
) -> edk::DateTime {
    edk::DateTime(crate::runtime::datetime::ymd_hms_to_date(
        arg1,
        arg2.unwrap_or(1),
        arg3.unwrap_or(1),
        arg4.unwrap_or(0),
        arg5.unwrap_or(0),
        arg6.unwrap_or(0),
    ))
}

#[edk::edk_cmd(
    name = "取现行时间", eg = "now", category = 12, state = OS_WL, symbol = "krnln_fnNow", const_name = FN_NOW,
    explain = "返回当前系统日期及时间"
)]
pub fn fn_now() -> edk::DateTime { edk::DateTime(crate::runtime::datetime::now_local()) }

#[edk::edk_cmd(
    name = "置现行时间", eg = "SetSysTime", category = 12, state = OS_WL, symbol = "krnln_fnSetSysTime", const_name = FN_SET_SYS_TIME,
    explain = "设置当前系统日期及时间。Linux 需要设置系统时钟的权限。成功返回真，失败返回假"
)]
pub fn fn_set_sys_time(
    #[arg(name = "欲设置的时间")] arg1: edk::DateTime,
) -> bool {
    crate::runtime::datetime::set_local_time(arg1.0)
}

#[edk::edk_cmd(
    name = "取日期", eg = "GetDatePart", category = 12, state = OS_WL, symbol = "krnln_fnGetDatePart", const_name = FN_GET_DATE_PART,
    explain = "返回一个日期时间型数据的日期部分，其小时、分钟、秒被固定设置为0时0分0秒"
)]
pub fn fn_get_date_part(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> edk::DateTime {
    let p = crate::runtime::datetime::date_to_ymd_hms(arg1.0);
    edk::DateTime(crate::runtime::datetime::ymd_hms_to_date(
        p.year, p.month, p.day, 0, 0, 0,
    ))
}

#[edk::edk_cmd(
    name = "取时间", eg = "GetTimePart", category = 12, state = OS_WL, symbol = "krnln_fnGetTimePart", const_name = FN_GET_TIME_PART,
    explain = "返回一个日期时间型数据的时间部分，其年、月、日被固定设置为2000年1月1日"
)]
pub fn fn_get_time_part(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> edk::DateTime {
    let p = crate::runtime::datetime::date_to_ymd_hms(arg1.0);
    edk::DateTime(crate::runtime::datetime::ymd_hms_to_date(
        2000, 1, 1, p.hour, p.minute, p.second,
    ))
}

#[edk::edk_cmd(
    name = "取和历文本", eg = "GetJPDate", category = 12, state = CommandState(CommandState::HIDDEN.raw() | OS_WL.raw()), symbol = "krnln_fnGetJPDate", const_name = FN_GET_JP_DATE,
    explain = "保留"
)]
pub fn fn_get_jp_date(
    #[arg(name = "时间")] arg1: edk::DateTime,
) -> String {
    let p = crate::runtime::datetime::date_to_ymd_hms(arg1.0);
    let ymd = p.year * 10_000 + p.month * 100 + p.day;
    let (era, era_year) = if ymd >= 2019_0501 {
        ("令和", p.year - 2018)
    } else if ymd >= 1989_0108 {
        ("平成", p.year - 1988)
    } else if ymd >= 1926_1225 {
        ("昭和", p.year - 1925)
    } else if ymd >= 1912_0730 {
        ("大正", p.year - 1911)
    } else if ymd >= 1868_0125 {
        ("明治", p.year - 1867)
    } else {
        return String::new();
    };
    if era_year == 1 {
        format!("{era}元年{}月{}日", p.month, p.day)
    } else {
        format!("{era}{era_year}年{}月{}日", p.month, p.day)
    }
}
