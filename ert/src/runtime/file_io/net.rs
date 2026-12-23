use super::*;

pub fn get_host_name() -> String {
    #[cfg(windows)]
    {
        win_api::net_get_host_name()
    }
    #[cfg(target_os = "linux")]
    {
        linux::hostname()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        String::new()
    }
}

pub fn host_name_to_ip(host: &str) -> String {
    if host.is_empty() {
        return String::new();
    }
    #[cfg(windows)]
    {
        win_api::net_host_to_ip(host)
    }
    #[cfg(target_os = "linux")]
    {
        linux::to_ip(host)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = host;
        String::new()
    }
}

pub fn ip_to_host_name(ip: &str) -> String {
    if ip.is_empty() {
        return String::new();
    }
    #[cfg(windows)]
    {
        win_api::net_ip_to_host(ip)
    }
    #[cfg(target_os = "linux")]
    {
        linux::reverse(ip).unwrap_or_default()
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = ip;
        String::new()
    }
}

pub fn ping(host: &str, timeout_ms: i32) -> i32 {
    if host.is_empty() {
        return -1;
    }
    let timeout = if timeout_ms <= 0 { 10000 } else { timeout_ms };
    #[cfg(windows)]
    {
        win_api::net_ping(host, timeout as u32)
    }
    #[cfg(target_os = "linux")]
    {
        linux::ping(host, timeout).unwrap_or(-1)
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = timeout;
        -1
    }
}
