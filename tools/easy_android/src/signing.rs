//! Both packaging backends produce unsigned APKs. Only this module opens a keystore.
use crate::util::{home_dir, java_tool, run_cmd, ToolError, ToolResult};
use serde_json::Value;
use std::env;
use std::fs;
use std::io::{self, Read};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

const STORE: &str = "EASY_ANDROID_STORE_PASSWORD";
const KEY: &str = "EASY_ANDROID_KEY_PASSWORD";

#[derive(Clone, Default, Debug)]
pub struct Signing {
    pub release: Option<bool>,
    pub keystore: Option<PathBuf>,
    pub alias: Option<String>,
    pub stdin: bool,
    pub generate: bool,
}

impl Signing {
    pub fn configure(&mut self, value: Option<&Value>, base: &Path, adb: bool) -> ToolResult<()> {
        let mut release = false;
        if let Some(v) = value {
            let obj = v
                .as_object()
                .ok_or_else(|| ToolError::msg("signing must be an object"))?;
            if obj
                .keys()
                .any(|k| !matches!(k.as_str(), "mode" | "keystore" | "alias"))
            {
                return Err(ToolError::msg(
                    "signing 仅允许 mode、keystore 和 alias，请勿在工程中保存密码",
                ));
            }
            release = match v["mode"].as_str() {
                Some("release") => true,
                Some("debug") => false,
                _ => return Err(ToolError::msg("signing.mode 必须是 debug 或 release")),
            };
            if let Some(path) = obj.get("keystore") {
                let path = path
                    .as_str()
                    .ok_or_else(|| ToolError::msg("signing.keystore must be a path"))?;
                if !path.trim().is_empty() {
                    self.keystore.get_or_insert_with(|| base.join(path));
                }
            }
            if let Some(alias) = obj.get("alias") {
                self.alias.get_or_insert(
                    alias
                        .as_str()
                        .ok_or_else(|| ToolError::msg("signing.alias must be a string"))?
                        .to_owned(),
                );
            }
        }
        if adb && self.release == Some(true) {
            return Err(ToolError::msg("发布签名不能用于 ADB 调试"));
        }
        self.release = Some(!adb && self.release.unwrap_or(release));
        if self.is_release() {
            let path = self.path()?;
            self.key_alias()?;
            if !path.is_file() {
                return Err(ToolError::msg(format!(
                    "找不到发布密钥库：{}",
                    path.display()
                )));
            }
        } else if self.stdin {
            return Err(ToolError::msg("发布签名已关闭，请重新确认 Android 配置"));
        }
        Ok(())
    }

    pub fn is_release(&self) -> bool {
        self.release == Some(true)
    }

    fn path(&self) -> ToolResult<&Path> {
        self.keystore
            .as_deref()
            .filter(|p| !p.as_os_str().is_empty())
            .ok_or_else(|| ToolError::msg("请指定发布密钥库 --keystore"))
    }

    fn key_alias(&self) -> ToolResult<&str> {
        self.alias
            .as_deref()
            .filter(|s| !s.trim().is_empty() && !s.starts_with('-') && !s.contains(['\r', '\n']))
            .ok_or_else(|| ToolError::msg("请指定有效的证书别名 --key-alias"))
    }

    pub fn generate_key(&self, passwords: &Passwords) -> ToolResult<()> {
        let path = self.path()?;
        let alias = self.key_alias()?;
        let kind = match path
            .extension()
            .and_then(|e| e.to_str())
            .unwrap_or("")
            .to_ascii_lowercase()
            .as_str()
        {
            "jks" => "JKS",
            "p12" | "pfx" => "PKCS12",
            _ => return Err(ToolError::msg("新密钥库文件名需要以 .p12 或 .jks 结尾")),
        };
        if passwords.store.chars().count() < 6 || passwords.key.chars().count() < 6 {
            return Err(ToolError::msg("新密钥库和私钥密码至少 6 个字符"));
        }
        if kind == "PKCS12" && passwords.store != passwords.key {
            return Err(ToolError::msg(
                "新建 P12 时请将私钥密码留空或设为与库密码相同",
            ));
        }
        generate(path, alias, kind, passwords, false)
    }
}

// Never include passwords in PackageOptions, argv, diagnostics or Gradle files.
pub struct Passwords {
    store: String,
    key: String,
}

impl Passwords {
    pub fn read(stdin: bool) -> ToolResult<Self> {
        let (store, key) = if stdin {
            let mut buf = String::new();
            io::stdin().take(4097).read_to_string(&mut buf)?;
            let Some((s, k)) = buf.split_once('\n') else {
                return Err(ToolError::msg("签名输入不完整"));
            };
            if buf.len() > 4096 || k.contains('\n') {
                return Err(ToolError::msg("签名输入格式无效"));
            }
            (s.to_owned(), k.to_owned())
        } else {
            (
                env::var(STORE).unwrap_or_default(),
                env::var(KEY).unwrap_or_default(),
            )
        };
        if store.is_empty()
            || store.contains(['\r', '\n', '\0'])
            || key.contains(['\r', '\n', '\0'])
        {
            return Err(ToolError::msg("请在程序配置中输入发布密码，或设置 EASY_ANDROID_STORE_PASSWORD 和可选的 EASY_ANDROID_KEY_PASSWORD"));
        }
        Ok(Self {
            key: if key.is_empty() { store.clone() } else { key },
            store,
        })
    }

    pub fn debug() -> Self {
        Self {
            store: "android".into(),
            key: "android".into(),
        }
    }

    fn apply(&self, cmd: &mut Command) {
        cmd.env(STORE, &self.store)
            .env(KEY, &self.key)
            .stdin(Stdio::null());
    }
}

fn generate(
    path: &Path,
    alias: &str,
    kind: &str,
    passwords: &Passwords,
    debug: bool,
) -> ToolResult<()> {
    if path.exists() {
        return Err(ToolError::msg(
            "密钥库已存在，请选择其他文件名。已有证书可直接使用。",
        ));
    }
    let parent = path
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    fs::create_dir_all(parent)?;
    let temp = tempfile::tempdir_in(parent)?;
    let pending = temp.path().join("new.keystore");
    let mut cmd = Command::new(java_tool("keytool"));
    passwords.apply(&mut cmd);
    let status = cmd
        .args(["-genkeypair", "-alias", alias, "-keystore"])
        .arg(&pending)
        .args([
            "-storetype",
            kind,
            "-storepass:env",
            STORE,
            "-keypass:env",
            KEY,
            "-keyalg",
            "RSA",
            "-keysize",
            if debug { "2048" } else { "3072" },
            "-validity",
            if debug { "3650" } else { "10000" },
            "-dname",
            if debug {
                "CN=OpenEasy Debug"
            } else {
                "CN=Android Release"
            },
        ])
        .status()
        .map_err(|e| ToolError::msg(format!("无法启动 JDK keytool：{e}")))?;
    if !status.success() {
        return Err(ToolError::msg("密钥库生成失败，请检查密码及 JDK 设置"));
    }
    // Publish only a complete key, without replacing a concurrently created file.
    let mut file = tempfile::NamedTempFile::new_in(parent)?;
    io::copy(&mut fs::File::open(pending)?, &mut file)?;
    file.as_file().sync_all()?;
    file.persist_noclobber(path)
        .map_err(|e| ToolError::msg(format!("无法保存密钥库：{}", e.error)))?;
    println!("密钥库已生成：{}", path.display());
    Ok(())
}

pub fn sign(
    config: &Signing,
    passwords: &Passwords,
    debug_key: Option<&Path>,
    tools: &Path,
    aligned: &Path,
    signed: &Path,
) -> ToolResult<()> {
    let (path, alias) = if config.is_release() {
        (config.path()?.to_owned(), config.key_alias()?)
    } else {
        let path = debug_key
            .map(Path::to_owned)
            .unwrap_or_else(|| home_dir().join(".android").join("openeasy-debug.p12"));
        if !path.exists() {
            generate(&path, "openeasy", "PKCS12", passwords, true)?;
        }
        (path, "openeasy")
    };
    let jar = tools.join("lib").join("apksigner.jar");
    let java = java_tool("java");
    let mut cmd = Command::new(&java);
    passwords.apply(&mut cmd);
    let status = cmd
        .arg("-jar")
        .arg(&jar)
        .args(["sign", "--ks"])
        .arg(path)
        .args([
            "--ks-key-alias",
            alias,
            "--ks-pass",
            &format!("env:{STORE}"),
            "--key-pass",
            &format!("env:{KEY}"),
            "--out",
        ])
        .arg(signed)
        .arg(aligned)
        .status()?;
    if !status.success() {
        return Err(ToolError::msg("APK 签名失败，请检查密钥库、别名和密码"));
    }
    run_cmd(
        &java,
        [Path::new("-jar"), &jar, Path::new("verify"), signed],
        None,
    )
}
