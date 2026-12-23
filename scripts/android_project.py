"""Project-local Android settings shared by the lightweight and Gradle backends."""
import hashlib
import json
import re
import shutil
import xml.etree.ElementTree as ET

from android_aar import ANDROID, placeholder


def load_settings(args):
    origin = args.source_origin or args.project or args.lib
    settings = args.android_config or origin.with_suffix(".android.json")
    cfg = {}
    if args.android_config or settings.is_file():
        cfg = json.loads(settings.read_text(encoding="utf-8-sig"))
        if not isinstance(cfg, dict):
            raise ValueError(f"{settings}: expected an object")
        allowed = {"backend", "appId", "label", "icon", "versionCode", "versionName", "debugPort",
                   "compileSdk", "manifestOverlays", "manifestPlaceholders", "gradleFiles"}
        extra = set(cfg) - allowed
        if extra:
            raise ValueError(f"{settings}: unknown Android settings {sorted(extra)}")
    args.project_dir = origin.resolve().parent
    args.backend = args.backend or cfg.get("backend", "auto")
    if args.backend not in ("auto", "light", "gradle"):
        raise ValueError("Android backend must be auto, light or gradle")
    if args.adb_debug and args.debug_port is None:
        args.debug_port = cfg.get("debugPort")
        if args.debug_port is not None and (type(args.debug_port) is not int or not 1 <= args.debug_port <= 65535):
            raise ValueError("debugPort must be an integer in 1..65535")
    args.app_id = args.app_id or cfg.get("appId") or args.default_app_id
    if not args.app_id:
        identity = hashlib.sha256(origin.stem.encode("utf-8")).hexdigest()[:32]
        args.app_id = "org.alongscode.openeasy.p" + identity
    if not isinstance(args.app_id, str) or not re.fullmatch(r"[a-zA-Z][a-zA-Z0-9_]*(\.[a-zA-Z][a-zA-Z0-9_]*)+", args.app_id):
        raise ValueError("An Android application ID must contain at least two valid segments")
    args.label = args.label or cfg.get("label") or args.default_label or "OpenEasy"
    args.version_name = args.version_name or cfg.get("versionName", "1.0")
    if not all(isinstance(v, str) and v.strip() for v in (args.label, args.version_name)):
        raise ValueError("label and versionName must be nonempty strings")
    if args.version_code is None:
        args.version_code = cfg.get("versionCode", 1)
    if type(args.version_code) is not int or not 1 <= args.version_code <= 2100000000:
        raise ValueError("versionCode must be an integer in 1..2100000000")
    if args.compile_sdk is None:
        args.compile_sdk = cfg.get("compileSdk")
    if args.compile_sdk is not None and (type(args.compile_sdk) is not int or args.compile_sdk < 28):
        raise ValueError("compileSdk must be an API level >= 28")
    if not args.icon and cfg.get("icon"):
        if not isinstance(cfg["icon"], str):
            raise ValueError("icon must be a file path")
        args.icon = settings.parent / cfg["icon"]
    if args.icon and not args.icon.is_file():
        raise ValueError(f"Android launcher icon not found: {args.icon}")
    files = cfg.get("gradleFiles", [])
    if not isinstance(files, list) or not all(isinstance(p, str) for p in files):
        raise ValueError("gradleFiles must be an array of SDK JSON file names")
    args.gradle_file[:0] = [settings.parent / p for p in files]
    overlays = cfg.get("manifestOverlays", [])
    if not isinstance(overlays, list) or not all(isinstance(p, str) for p in overlays):
        raise ValueError("manifestOverlays must be an array of file names")
    args.manifest_overlay[:0] = [settings.parent / p for p in overlays]
    values = cfg.get("manifestPlaceholders", {})
    if not isinstance(values, dict) or not all(isinstance(v, str) and "=" not in k for k, v in values.items()):
        raise ValueError("manifestPlaceholders must map keys to strings")
    args.manifest_placeholder[:0] = [placeholder(f"{k}={v}") for k, v in values.items()]


def launcher_icon(source, res, application):
    if not source:
        return
    suffix = source.suffix.lower()
    if suffix not in (".png", ".webp", ".jpg", ".jpeg", ".xml"):
        raise ValueError("Use a PNG, WebP, JPEG or Android vector drawable XML launcher icon")
    if suffix == ".xml":
        raw = source.read_bytes()
        if b"<!DOCTYPE" in raw.replace(b"\0", b"").upper() or ET.fromstring(raw).tag != "vector":
            raise ValueError("Expected a vector drawable, not SVG or an arbitrary XML file")
    folder = res / ("mipmap-anydpi" if suffix == ".xml" else "mipmap-xxxhdpi")
    folder.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, folder / ("oe_launcher" + (".jpg" if suffix == ".jpeg" else suffix)))
    for key in ("icon", "roundIcon"):
        application.set(ANDROID + key, "@mipmap/oe_launcher")
