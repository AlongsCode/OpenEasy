//! MySQL TCP connection, Handshake v10 + Auth, and Command execution.

use std::io::{self, BufReader, BufWriter};
use std::net::{TcpStream, ToSocketAddrs};
use std::time::Duration;

use super::crypto;
use super::packet::*;

#[derive(Clone, Debug)]
pub struct MysqlError {
    pub code: u16,
    pub message: String,
}

impl MysqlError {
    pub fn client(msg: impl Into<String>) -> Self {
        Self {
            code: 2000,
            message: msg.into(),
        }
    }

    pub fn from_io(e: io::Error) -> Self {
        Self {
            code: 2003,
            message: e.to_string(),
        }
    }
}

/// Stored text-protocol result set with `libmysql`-compatible row cursor semantics.
#[derive(Clone, Debug)]
pub struct MysqlResult {
    pub fields: Vec<ColumnDef>,
    pub rows: Vec<Vec<Option<Vec<u8>>>>,
    pub cursor: usize,
}

impl MysqlResult {
    pub fn num_rows(&self) -> u64 {
        self.rows.len() as u64
    }

    pub fn num_fields(&self) -> usize {
        self.fields.len()
    }

    pub fn find_field(&self, name: &str) -> Option<usize> {
        self.fields.iter().position(|f| f.name == name)
    }

    /// Peeks the current row without advancing `cursor` (exact `e_mysql_fetch_text` behavior:
    /// if `cursor >= rows.len()`, falls back to the last row if the result set is non-empty).
    pub fn peek_row(&self) -> Option<&[Option<Vec<u8>>]> {
        if self.rows.is_empty() {
            return None;
        }
        let idx = if self.cursor < self.rows.len() {
            self.cursor
        } else {
            self.rows.len() - 1
        };
        Some(&self.rows[idx])
    }

    /// Advances `cursor` by 1 if a row existed at the current position (`mysql_fetch_row != NULL`).
    pub fn next_row(&mut self) -> bool {
        if self.cursor < self.rows.len() {
            self.cursor += 1;
            true
        } else {
            false
        }
    }

    /// Moves `cursor` backward by 1 and returns the new position.
    pub fn prev_row(&mut self) -> i64 {
        if self.cursor > 0 {
            self.cursor -= 1;
        }
        self.cursor as i64
    }

    /// Seeks to 0-based `pos` (`e_mysql_row_seek`: fails if `pos >= num_rows`).
    pub fn seek_row(&mut self, pos: u64) -> bool {
        if pos >= self.rows.len() as u64 {
            return false;
        }
        self.cursor = pos as usize;
        true
    }

    pub fn seek_head(&mut self) {
        self.cursor = 0;
    }

    pub fn seek_tail(&mut self) {
        self.cursor = self.rows.len().saturating_sub(1);
    }
}

struct HandshakeV10 {
    server_version: String,
    server_caps: u32,
    scramble: Vec<u8>,
    auth_plugin: String,
}

fn parse_handshake_v10(payload: &[u8]) -> Result<HandshakeV10, MysqlError> {
    if payload.first() == Some(&0xFF) {
        if let Some(err) = parse_err_packet(payload) {
            return Err(MysqlError {
                code: err.code,
                message: err.message,
            });
        }
    }
    let mut c = Cursor::new(payload);
    let proto_ver = c
        .read_u8()
        .ok_or_else(|| MysqlError::client("Empty handshake packet"))?;
    if proto_ver != 10 {
        return Err(MysqlError::client(format!(
            "Unsupported MySQL protocol version: {proto_ver}"
        )));
    }
    let server_version = c
        .read_nul_string()
        .ok_or_else(|| MysqlError::client("Truncated server version"))?;
    let _conn_id = c
        .read_u32_le()
        .ok_or_else(|| MysqlError::client("Truncated connection id"))?;
    let part1 = c
        .read_bytes(8)
        .ok_or_else(|| MysqlError::client("Truncated auth salt part 1"))?;
    let _filler = c.read_u8();
    let cap_lo = c.read_u16_le().unwrap_or(0) as u32;
    let _charset = c.read_u8().unwrap_or(0);
    let _status = c.read_u16_le().unwrap_or(0);
    let cap_hi = c.read_u16_le().unwrap_or(0) as u32;
    let server_caps = cap_lo | (cap_hi << 16);
    let auth_data_len = c.read_u8().unwrap_or(0) as usize;
    let _ = c.skip(10); // reserved

    let mut scramble = Vec::with_capacity(20);
    scramble.extend_from_slice(part1);
    if (server_caps & CLIENT_SECURE_CONNECTION) != 0 && c.remaining() > 0 {
        let part2_len = auth_data_len.saturating_sub(8).max(13).min(c.remaining());
        if let Some(part2) = c.read_bytes(part2_len) {
            let trimmed = if part2.last() == Some(&0) {
                &part2[..part2.len() - 1]
            } else {
                part2
            };
            scramble.extend_from_slice(trimmed);
        }
    }

    let auth_plugin = if (server_caps & CLIENT_PLUGIN_AUTH) != 0 && c.remaining() > 0 {
        c.read_nul_string()
            .unwrap_or_else(|| String::from_utf8_lossy(c.rest()).into_owned())
    } else {
        "mysql_native_password".to_string()
    };

    Ok(HandshakeV10 {
        server_version,
        server_caps,
        scramble,
        auth_plugin,
    })
}

fn compute_auth_response(plugin: &str, password: &[u8], scramble: &[u8]) -> Vec<u8> {
    match plugin {
        "caching_sha2_password" => crypto::caching_sha2_password(password, scramble),
        "mysql_clear_password" => {
            let mut v = password.to_vec();
            v.push(0);
            v
        }
        "sha256_password" => {
            if password.is_empty() {
                vec![0]
            } else {
                // Request RSA public key on plain TCP.
                vec![0x01]
            }
        }
        _ => crypto::mysql_native_password(password, scramble),
    }
}

fn pick_charset_id(server_version: &str) -> u8 {
    // Use utf8mb4_general_ci (45) for MySQL 5.5+ / MariaDB / 8.x, fallback to utf8_general_ci (33) for <5.5.
    let mut parts = server_version.split(|c: char| !c.is_ascii_digit());
    let major: u32 = parts.next().and_then(|s| s.parse().ok()).unwrap_or(8);
    let minor: u32 = parts.next().and_then(|s| s.parse().ok()).unwrap_or(0);
    if major > 5 || (major == 5 && minor >= 5) {
        45
    } else {
        33
    }
}

pub struct MysqlConn {
    reader: BufReader<TcpStream>,
    writer: BufWriter<TcpStream>,
    caps: u32,
    pub server_version: String,
    pub last_errno: u16,
    pub last_error: String,
    pub affected_rows: i64,
    pub last_insert_id: u64,
    pub pending_result: Option<MysqlResult>,
}

impl MysqlConn {
    pub fn connect(
        host: &str,
        port: u16,
        user: &str,
        password: &str,
        database: Option<&str>,
    ) -> Result<Self, MysqlError> {
        let effective_host = if host.is_empty() { "127.0.0.1" } else { host };
        let addr_str = format!("{effective_host}:{port}");
        let addrs: Vec<_> = addr_str
            .to_socket_addrs()
            .map_err(MysqlError::from_io)?
            .collect();
        if addrs.is_empty() {
            return Err(MysqlError::client(format!(
                "Cannot resolve host: {effective_host}"
            )));
        }
        let mut last_io_err = None;
        let mut connected = None;
        for addr in addrs {
            match TcpStream::connect_timeout(&addr, Duration::from_secs(15)) {
                Ok(s) => {
                    connected = Some(s);
                    break;
                }
                Err(e) => last_io_err = Some(e),
            }
        }
        let stream = match connected {
            Some(s) => s,
            None => {
                return Err(MysqlError::from_io(last_io_err.unwrap_or_else(|| {
                    io::Error::new(io::ErrorKind::ConnectionRefused, "Connection refused")
                })))
            }
        };
        let _ = stream.set_nodelay(true);
        let reader_stream = stream.try_clone().map_err(MysqlError::from_io)?;
        let mut reader = BufReader::new(reader_stream);
        let mut writer = BufWriter::new(stream);

        // 1. Read Server Handshake v10
        let (hs_pkt, seq) = read_packet(&mut reader).map_err(MysqlError::from_io)?;
        let hs = parse_handshake_v10(&hs_pkt)?;

        // 2. Negotiate capabilities
        let mut caps = CLIENT_LONG_PASSWORD
            | CLIENT_LONG_FLAG
            | CLIENT_PROTOCOL_41
            | CLIENT_TRANSACTIONS
            | CLIENT_SECURE_CONNECTION;
        if database.is_some_and(|d| !d.is_empty()) {
            caps |= CLIENT_CONNECT_WITH_DB;
        }
        if (hs.server_caps & CLIENT_PLUGIN_AUTH) != 0 {
            caps |= CLIENT_PLUGIN_AUTH;
        }
        if (hs.server_caps & CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA) != 0 {
            caps |= CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA;
        }
        if (hs.server_caps & CLIENT_DEPRECATE_EOF) != 0 {
            caps |= CLIENT_DEPRECATE_EOF;
        }
        caps &= hs.server_caps | CLIENT_PROTOCOL_41 | CLIENT_SECURE_CONNECTION;

        let mut plugin = hs.auth_plugin.clone();
        let mut scramble = hs.scramble.clone();
        let auth_resp = compute_auth_response(&plugin, password.as_bytes(), &scramble);

        // 3. Build HandshakeResponse41
        let mut resp = Vec::with_capacity(128);
        resp.extend_from_slice(&caps.to_le_bytes());
        resp.extend_from_slice(&(0x0100_0000u32).to_le_bytes()); // max_packet_size = 16 MiB
        resp.push(pick_charset_id(&hs.server_version));
        resp.resize(resp.len() + 23, 0); // filler
        resp.extend_from_slice(user.as_bytes());
        resp.push(0);
        if (caps & CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA) != 0 {
            write_lenenc_int(&mut resp, auth_resp.len() as u64);
            resp.extend_from_slice(&auth_resp);
        } else if (caps & CLIENT_SECURE_CONNECTION) != 0 {
            resp.push(auth_resp.len() as u8);
            resp.extend_from_slice(&auth_resp);
        } else {
            resp.extend_from_slice(&auth_resp);
            resp.push(0);
        }
        if (caps & CLIENT_CONNECT_WITH_DB) != 0 {
            if let Some(db) = database {
                resp.extend_from_slice(db.as_bytes());
                resp.push(0);
            }
        }
        if (caps & CLIENT_PLUGIN_AUTH) != 0 {
            resp.extend_from_slice(plugin.as_bytes());
            resp.push(0);
        }

        let _ = write_packet(&mut writer, &resp, seq).map_err(MysqlError::from_io)?;

        // 4. Complete auth handshake loop (OK / ERR / AuthSwitch / AuthMoreData)
        loop {
            let (pkt, next_seq) = read_packet(&mut reader).map_err(MysqlError::from_io)?;
            let seq = next_seq;
            if pkt.is_empty() {
                return Err(MysqlError::client("Unexpected empty auth response"));
            }
            match pkt[0] {
                0x00 => {
                    // OK_Packet -> authenticated!
                    break;
                }
                0xFF => {
                    let err = parse_err_packet(&pkt)
                        .unwrap_or_else(|| ErrPacket {
                            code: 1045,
                            sql_state: String::new(),
                            message: "Authentication failed".to_string(),
                        });
                    return Err(MysqlError {
                        code: err.code,
                        message: err.message,
                    });
                }
                0xFE => {
                    // AuthSwitchRequest
                    let mut c = Cursor::new(&pkt[1..]);
                    plugin = c
                        .read_nul_string()
                        .unwrap_or_else(|| "mysql_native_password".to_string());
                    let rest = c.rest();
                    let trimmed = if rest.last() == Some(&0) {
                        &rest[..rest.len() - 1]
                    } else {
                        rest
                    };
                    scramble = trimmed.to_vec();
                    let switch_resp =
                        compute_auth_response(&plugin, password.as_bytes(), &scramble);
                    let _ = write_packet(&mut writer, &switch_resp, seq)
                        .map_err(MysqlError::from_io)?;
                }
                0x01 => {
                    // AuthMoreData
                    if plugin == "caching_sha2_password" {
                        match pkt.get(1).copied() {
                            Some(0x03) => {
                                // Fast auth succeeded; next packet is OK_Packet.
                                continue;
                            }
                            Some(0x04) => {
                                // Perform full authentication over non-TLS TCP: request RSA pubkey.
                                if password.is_empty() {
                                    let _ = write_packet(&mut writer, &[0x00], seq)
                                        .map_err(MysqlError::from_io)?;
                                } else {
                                    let _ = write_packet(&mut writer, &[0x02], seq)
                                        .map_err(MysqlError::from_io)?;
                                    let (pk_pkt, pk_next_seq) =
                                        read_packet(&mut reader).map_err(MysqlError::from_io)?;
                                    if pk_pkt.first() == Some(&0xFF) {
                                        let err = parse_err_packet(&pk_pkt).unwrap();
                                        return Err(MysqlError {
                                            code: err.code,
                                            message: err.message,
                                        });
                                    }
                                    if pk_pkt.first() != Some(&0x01) || pk_pkt.len() < 2 {
                                        return Err(MysqlError::client(
                                            "Expected RSA public key from server",
                                        ));
                                    }
                                    let pem = &pk_pkt[1..];
                                    let encrypted = crypto::rsa_encrypt_password(
                                        pem,
                                        password.as_bytes(),
                                        &scramble,
                                    )
                                    .ok_or_else(|| {
                                        MysqlError::client("RSA-OAEP password encryption failed")
                                    })?;
                                    let _ = write_packet(&mut writer, &encrypted, pk_next_seq)
                                        .map_err(MysqlError::from_io)?;
                                }
                            }
                            _ => {
                                return Err(MysqlError::client(
                                    "Unexpected caching_sha2_password AuthMoreData",
                                ));
                            }
                        }
                    } else if plugin == "sha256_password" && pkt.len() > 1 {
                        let pem = &pkt[1..];
                        let encrypted =
                            crypto::rsa_encrypt_password(pem, password.as_bytes(), &scramble)
                                .ok_or_else(|| {
                                    MysqlError::client("RSA-OAEP password encryption failed")
                                })?;
                        let _ = write_packet(&mut writer, &encrypted, seq)
                            .map_err(MysqlError::from_io)?;
                    } else {
                        return Err(MysqlError::client(format!(
                            "Unsupported AuthMoreData for plugin {plugin}"
                        )));
                    }
                }
                other => {
                    return Err(MysqlError::client(format!(
                        "Unexpected handshake response header: 0x{other:02X}"
                    )));
                }
            }
        }

        Ok(Self {
            reader,
            writer,
            caps,
            server_version: hs.server_version,
            last_errno: 0,
            last_error: String::new(),
            affected_rows: 0,
            last_insert_id: 0,
            pending_result: None,
        })
    }

    pub fn is_mysql_8_plus(&self) -> bool {
        if self.server_version.to_ascii_lowercase().contains("mariadb") {
            return false;
        }
        self.server_version
            .split(|c: char| !c.is_ascii_digit())
            .next()
            .and_then(|s| s.parse::<u32>().ok())
            .is_some_and(|major| major >= 8)
    }

    fn clear_error(&mut self) {
        self.last_errno = 0;
        self.last_error.clear();
    }

    fn record_error(&mut self, err: MysqlError) {
        self.last_errno = err.code;
        self.last_error = err.message;
        self.affected_rows = -1;
    }

    fn send_command(&mut self, cmd: u8, payload: &[u8]) -> Result<(), MysqlError> {
        let mut buf = Vec::with_capacity(1 + payload.len());
        buf.push(cmd);
        buf.extend_from_slice(payload);
        write_packet(&mut self.writer, &buf, 0).map_err(MysqlError::from_io)?;
        Ok(())
    }

    fn read_simple_ok(&mut self) -> Result<OkPacket, MysqlError> {
        let (pkt, _) = read_packet(&mut self.reader).map_err(MysqlError::from_io)?;
        if pkt.first() == Some(&0xFF) {
            let err = parse_err_packet(&pkt).unwrap_or_else(|| ErrPacket {
                code: 2000,
                sql_state: String::new(),
                message: "Server error".to_string(),
            });
            return Err(MysqlError {
                code: err.code,
                message: err.message,
            });
        }
        parse_ok_packet(&pkt).ok_or_else(|| MysqlError::client("Expected OK packet"))
    }

    /// Executes a SQL query via `COM_QUERY`.
    /// On SELECT/SHOW queries, stores the complete result set in `self.pending_result`.
    pub fn query(&mut self, sql: &[u8]) -> bool {
        self.clear_error();
        self.pending_result = None;

        if let Err(e) = self.send_command(COM_QUERY, sql) {
            self.record_error(e);
            return false;
        }

        match self.read_query_response() {
            Ok(()) => true,
            Err(e) => {
                self.record_error(e);
                false
            }
        }
    }

    fn read_query_response(&mut self) -> Result<(), MysqlError> {
        let (first_pkt, _) = read_packet(&mut self.reader).map_err(MysqlError::from_io)?;
        if first_pkt.is_empty() {
            return Err(MysqlError::client("Empty query response"));
        }

        match first_pkt[0] {
            0x00 => {
                let ok = parse_ok_packet(&first_pkt)
                    .ok_or_else(|| MysqlError::client("Invalid OK packet"))?;
                self.affected_rows = ok.affected_rows as i64;
                self.last_insert_id = ok.last_insert_id;
                Ok(())
            }
            0xFF => {
                let err = parse_err_packet(&first_pkt).unwrap_or_else(|| ErrPacket {
                    code: 2000,
                    sql_state: String::new(),
                    message: "Query failed".to_string(),
                });
                Err(MysqlError {
                    code: err.code,
                    message: err.message,
                })
            }
            0xFB => {
                // LOCAL INFILE request is not supported in this client; send empty packet to abort.
                let _ = write_packet(&mut self.writer, &[], 2);
                Err(MysqlError::client("LOAD DATA LOCAL INFILE is not supported"))
            }
            _ => {
                let mut c = Cursor::new(&first_pkt);
                let col_count = c
                    .read_lenenc_int()
                    .ok_or_else(|| MysqlError::client("Invalid column count"))?
                    as usize;
                let (rs, more) = self.read_result_set(col_count)?;
                self.pending_result = Some(rs);
                self.affected_rows = -1;
                if more {
                    self.drain_extra_results();
                }
                Ok(())
            }
        }
    }

    fn read_result_set(&mut self, col_count: usize) -> Result<(MysqlResult, bool), MysqlError> {
        let deprecate_eof = (self.caps & CLIENT_DEPRECATE_EOF) != 0;
        let mut fields = Vec::with_capacity(col_count);
        for _ in 0..col_count {
            let (pkt, _) = read_packet(&mut self.reader).map_err(MysqlError::from_io)?;
            if pkt.first() == Some(&0xFF) {
                let err = parse_err_packet(&pkt).unwrap();
                return Err(MysqlError {
                    code: err.code,
                    message: err.message,
                });
            }
            let col = parse_column_def(&pkt)
                .ok_or_else(|| MysqlError::client("Invalid ColumnDefinition41 packet"))?;
            fields.push(col);
        }

        if !deprecate_eof {
            let (eof_pkt, _) = read_packet(&mut self.reader).map_err(MysqlError::from_io)?;
            if eof_pkt.first() == Some(&0xFF) {
                let err = parse_err_packet(&eof_pkt).unwrap();
                return Err(MysqlError {
                    code: err.code,
                    message: err.message,
                });
            }
        }

        let mut rows = Vec::new();
        let more_results;
        loop {
            let (pkt, _) = read_packet(&mut self.reader).map_err(MysqlError::from_io)?;
            if pkt.is_empty() {
                return Err(MysqlError::client("Empty row packet"));
            }
            if pkt[0] == 0xFF {
                let err = parse_err_packet(&pkt).unwrap();
                return Err(MysqlError {
                    code: err.code,
                    message: err.message,
                });
            }
            if pkt[0] == 0xFE && pkt.len() < MAX_PACKET_LEN {
                let status = if deprecate_eof {
                    parse_ok_packet(&pkt).map(|o| o.status_flags).unwrap_or(0)
                } else {
                    parse_eof_packet(&pkt).map(|e| e.status_flags).unwrap_or(0)
                };
                more_results = (status & SERVER_MORE_RESULTS_EXISTS) != 0;
                break;
            }
            let mut c = Cursor::new(&pkt);
            let mut row = Vec::with_capacity(col_count);
            for _ in 0..col_count {
                let cell = c
                    .read_text_cell()
                    .ok_or_else(|| MysqlError::client("Truncated result row"))?;
                row.push(cell);
            }
            rows.push(row);
        }

        Ok((
            MysqlResult {
                fields,
                rows,
                cursor: 0,
            },
            more_results,
        ))
    }

    fn drain_extra_results(&mut self) {
        loop {
            let Ok((pkt, _)) = read_packet(&mut self.reader) else {
                break;
            };
            if pkt.is_empty() || pkt[0] == 0xFF {
                break;
            }
            if pkt[0] == 0x00 {
                let more = parse_ok_packet(&pkt)
                    .is_some_and(|o| (o.status_flags & SERVER_MORE_RESULTS_EXISTS) != 0);
                if !more {
                    break;
                }
            } else {
                let mut c = Cursor::new(&pkt);
                let Some(col_count) = c.read_lenenc_int() else {
                    break;
                };
                match self.read_result_set(col_count as usize) {
                    Ok((_, true)) => continue,
                    _ => break,
                }
            }
        }
    }

    pub fn take_result(&mut self) -> Option<MysqlResult> {
        let rs = self.pending_result.take()?;
        self.affected_rows = rs.rows.len() as i64;
        Some(rs)
    }

    pub fn select_db(&mut self, db: &str) -> bool {
        self.clear_error();
        self.pending_result = None;
        if let Err(e) = self.send_command(COM_INIT_DB, db.as_bytes()) {
            self.record_error(e);
            return false;
        }
        match self.read_simple_ok() {
            Ok(_) => true,
            Err(e) => {
                self.record_error(e);
                false
            }
        }
    }

    pub fn stat(&mut self) -> Option<String> {
        self.clear_error();
        self.pending_result = None;
        if let Err(e) = self.send_command(COM_STATISTICS, &[]) {
            self.record_error(e);
            return None;
        }
        match read_packet(&mut self.reader) {
            Ok((pkt, _)) => {
                if pkt.first() == Some(&0xFF) {
                    if let Some(err) = parse_err_packet(&pkt) {
                        self.record_error(MysqlError {
                            code: err.code,
                            message: err.message,
                        });
                    }
                    None
                } else {
                    Some(String::from_utf8_lossy(&pkt).into_owned())
                }
            }
            Err(e) => {
                self.record_error(MysqlError::from_io(e));
                None
            }
        }
    }

    pub fn shutdown(&mut self) -> bool {
        self.clear_error();
        self.pending_result = None;
        if self.is_mysql_8_plus() {
            return self.query(b"SHUTDOWN");
        }
        if let Err(e) = self.send_command(COM_SHUTDOWN, &[0x00]) {
            self.record_error(e);
            return false;
        }
        match self.read_simple_ok() {
            Ok(_) => true,
            Err(e) => {
                // Fallback to SQL `SHUTDOWN` if COM_SHUTDOWN is deprecated/rejected.
                if e.code == 1047 {
                    return self.query(b"SHUTDOWN");
                }
                self.record_error(e);
                false
            }
        }
    }

    pub fn quit(&mut self) {
        let _ = self.send_command(COM_QUIT, &[]);
    }
}

impl Drop for MysqlConn {
    fn drop(&mut self) {
        self.quit();
    }
}
