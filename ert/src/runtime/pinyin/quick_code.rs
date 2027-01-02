//! Quick-code Pinyin matching (`[75] 输入字比较` — full, initial, and double Pinyin).

use super::table_phonetics::{
    PY_NAME_TAB, SP_FIRST_YM_CHAR, SP_FIRST_YM_CODE, SP_SM_CHAR, SP_SM_CODE, SP_YM_CHAR, SP_YM_CODE,
};
use super::{convert_nanfang_py, normalize_quick_initial, py_type, raw_readings};

#[derive(Clone, Debug)]
enum QuickAtom {
    /// Digit (`0..=9`), underscore (`_`), or ASCII letter (stored lowercase; originally uppercase in quick code).
    Ascii(u8),
    /// Exact non-ASCII Unicode character literal inside the quick code.
    LiteralChar(char),
    /// Pinyin code (`1..=55`), already normalized through `convert_nanfang_py`.
    PyCode(u8),
}

#[derive(Clone, Debug)]
struct QuickCandidate {
    /// `true` = strict (full pinyin or double pinyin), `false` = initial-pinyin mode.
    strict: bool,
    atoms: Vec<QuickAtom>,
    char_units: usize,
}

#[derive(Clone, Debug)]
enum TargetUnit {
    Ascii(u8),
    NonAscii {
        ch: char,
        readings: [(u8, u8); 3],
        count: usize,
    },
}

fn encode_target(text: &str, fuzzy: bool) -> Vec<TargetUnit> {
    let mut out = Vec::with_capacity(text.chars().count());
    for ch in text.chars() {
        if ch.is_ascii() {
            let mut b = ch as u8;
            if b.is_ascii_uppercase() {
                b = b.to_ascii_lowercase();
            }
            out.push(TargetUnit::Ascii(b));
        } else {
            let (raw, cnt) = raw_readings(ch);
            let mut readings = [(0u8, 0u8); 3];
            for i in 0..cnt {
                let lo = convert_nanfang_py((raw[i] & 0xFF) as u8, 0, fuzzy);
                let hi = convert_nanfang_py((raw[i] >> 8) as u8, lo, fuzzy);
                readings[i] = (lo, hi);
            }
            out.push(TargetUnit::NonAscii {
                ch,
                readings,
                count: cnt,
            });
        }
    }
    out
}

fn last_py_code(atoms: &[QuickAtom]) -> u8 {
    match atoms.last() {
        Some(QuickAtom::PyCode(c)) => *c,
        _ => 0,
    }
}

fn prepare_spy(
    rest: &str,
    prefix: &[QuickAtom],
    initial_state: Option<u8>,
    fuzzy: bool,
    out: &mut Vec<QuickCandidate>,
) {
    let mut cand = prefix.to_vec();
    if let Some(st) = initial_state {
        cand.push(QuickAtom::PyCode(st));
    }
    for (byte_idx, ch) in rest.char_indices() {
        let prev = last_py_code(&cand);
        let needs_final = py_type(prev) == 1;
        if ch.is_ascii_lowercase() || ch == ';' {
            let b = ch as u8;
            let mut alts = [0u8; 46];
            let mut count = 0usize;
            if needs_final {
                for i in 0..SP_YM_CHAR.len() {
                    if SP_YM_CHAR[i] == b {
                        alts[count] = SP_YM_CODE[i];
                        count += 1;
                    }
                }
            } else {
                for i in 0..SP_SM_CHAR.len() {
                    if SP_SM_CHAR[i] == b {
                        alts[count] = SP_SM_CODE[i];
                        count += 1;
                    }
                }
                for i in 0..SP_FIRST_YM_CHAR.len() {
                    if SP_FIRST_YM_CHAR[i] == b {
                        alts[count] = SP_FIRST_YM_CODE[i];
                        count += 1;
                    }
                }
            }
            if count == 0 {
                return;
            }
            let next_slice = &rest[byte_idx + ch.len_utf8()..];
            if out.len() < 100 {
                for &alt in &alts[1..count] {
                    prepare_spy(
                        next_slice,
                        &cand,
                        Some(convert_nanfang_py(alt, prev, fuzzy)),
                        fuzzy,
                        out,
                    );
                }
            }
            cand.push(QuickAtom::PyCode(convert_nanfang_py(alts[0], prev, fuzzy)));
            continue;
        }
        if needs_final {
            return;
        }
        if ch.is_ascii_digit() || ch == '_' {
            cand.push(QuickAtom::Ascii(ch as u8));
        } else if ch.is_ascii_uppercase() {
            cand.push(QuickAtom::Ascii((ch as u8).to_ascii_lowercase()));
        } else if !ch.is_ascii() {
            cand.push(QuickAtom::LiteralChar(ch));
        } else {
            return;
        }
    }
    if let Some(valid) = validate_candidate(true, cand) {
        out.push(valid);
    }
}

fn prepare_py(
    rest: &str,
    prefix: &[QuickAtom],
    strict: bool,
    initial_state: Option<u8>,
    fuzzy: bool,
    out: &mut Vec<QuickCandidate>,
) {
    let mut cand = prefix.to_vec();
    if let Some(st) = initial_state {
        cand.push(QuickAtom::PyCode(st));
    }
    let mut pos = 0usize;
    let bytes = rest.as_bytes();
    while pos < bytes.len() {
        let Some(ch) = rest[pos..].chars().next() else {
            break;
        };
        if ch.is_ascii_digit() || ch == '_' {
            cand.push(QuickAtom::Ascii(ch as u8));
            pos += 1;
        } else if ch.is_ascii_uppercase() {
            cand.push(QuickAtom::Ascii((ch as u8).to_ascii_lowercase()));
            pos += 1;
        } else if !ch.is_ascii() {
            cand.push(QuickAtom::LiteralChar(ch));
            pos += ch.len_utf8();
        } else if ch.is_ascii_lowercase() {
            let prev = last_py_code(&cand);
            let needs_final = strict && py_type(prev) == 1;
            let mut alts = [(0u8, 0usize); 56];
            let mut count = 0usize;
            let tail = &rest[pos..];
            for &(code, name) in PY_NAME_TAB {
                let kind = py_type(code);
                let ok = if needs_final {
                    kind == 2 || kind == 3
                } else {
                    kind == 1 || kind == 2
                };
                if !ok {
                    continue;
                }
                if tail.starts_with(name) {
                    alts[count] = (code, name.len());
                    count += 1;
                }
            }
            if count == 0 {
                return;
            }
            if out.len() < 100 {
                for &(code, len) in &alts[1..count] {
                    prepare_py(
                        &rest[pos + len..],
                        &cand,
                        strict,
                        Some(convert_nanfang_py(code, prev, fuzzy)),
                        fuzzy,
                        out,
                    );
                }
            }
            let (chosen_code, chosen_len) = alts[0];
            cand.push(QuickAtom::PyCode(convert_nanfang_py(
                chosen_code,
                prev,
                fuzzy,
            )));
            pos += chosen_len;
        } else {
            return;
        }
    }
    if let Some(valid) = validate_candidate(strict, cand) {
        out.push(valid);
    }
}

fn validate_candidate(strict: bool, atoms: Vec<QuickAtom>) -> Option<QuickCandidate> {
    if atoms.is_empty() {
        return None;
    }
    let mut pending = false;
    let mut units = 0usize;
    for atom in &atoms {
        match *atom {
            QuickAtom::Ascii(_) | QuickAtom::LiteralChar(_) => {
                if pending {
                    return None;
                }
                units += 1;
            }
            QuickAtom::PyCode(code) => {
                if !strict {
                    units += 1;
                } else if (1..=23).contains(&code) {
                    if pending {
                        return None;
                    }
                    pending = true;
                } else {
                    if !(24..=35).contains(&code) && !pending {
                        return None;
                    }
                    pending = false;
                    units += 1;
                }
            }
        }
    }
    if pending {
        return None;
    }
    Some(QuickCandidate {
        strict,
        atoms,
        char_units: units,
    })
}

fn match_candidate(cand: &QuickCandidate, target: &[TargetUnit]) -> bool {
    if cand.char_units != target.len() {
        return false;
    }
    let mut ai = 0usize;
    let mut ti = 0usize;
    while ai < cand.atoms.len() {
        if ti >= target.len() {
            return false;
        }
        match cand.atoms[ai] {
            QuickAtom::Ascii(b) => {
                ai += 1;
                match target[ti] {
                    TargetUnit::Ascii(tb) if tb == b => {}
                    _ => return false,
                }
            }
            QuickAtom::LiteralChar(c) => {
                ai += 1;
                match target[ti] {
                    TargetUnit::NonAscii { ch, .. } if ch == c => {}
                    _ => return false,
                }
            }
            QuickAtom::PyCode(code) => {
                ai += 1;
                if code == 0 || code > 35 {
                    return false;
                }
                let initial = code <= 23;
                let final_code = if cand.strict && initial {
                    if ai >= cand.atoms.len() {
                        return false;
                    }
                    match cand.atoms[ai] {
                        QuickAtom::PyCode(fc) => {
                            ai += 1;
                            fc
                        }
                        _ => return false,
                    }
                } else {
                    0
                };
                match target[ti] {
                    TargetUnit::NonAscii {
                        readings, count, ..
                    } if count > 0 => {
                        let matched = if !cand.strict && initial {
                            let target_init = normalize_quick_initial(code);
                            readings[..count]
                                .iter()
                                .any(|&(rsm, _)| normalize_quick_initial(rsm) == target_init)
                        } else {
                            readings[..count]
                                .iter()
                                .any(|&(rsm, rym)| rsm == code && rym == final_code)
                        };
                        if !matched {
                            return false;
                        }
                    }
                    _ => return false,
                }
            }
        }
        ti += 1;
    }
    ti == target.len()
}

/// `[75] 输入字比较`: matches a Pinyin quick-code (`quick`) against a normal UTF-8 string (`target`).
/// `mode_opt`: `1` = full/initial pinyin, `2` = double pinyin, `3` (or `None`) = auto-detect (`;` / `:`).
pub fn comp_quick_code(quick: &str, target: &str, fuzzy: bool, mode_opt: Option<i32>) -> bool {
    if quick.is_empty() && target.is_empty() {
        return true;
    }
    if quick.is_empty() || target.is_empty() {
        return false;
    }

    let mut mode = mode_opt.unwrap_or(3).clamp(1, 3);
    let mut query = quick;
    if mode == 3 {
        mode = 1;
        if let Some(rest) = query.strip_prefix(';') {
            query = rest;
        } else if let Some(rest) = query.strip_prefix(':') {
            query = rest;
            mode = 2;
        }
    }

    // Strip optional apostrophe selector (`'`) matching `PrepareComparePYQuickStr`.
    if let Some(pos) = query.find('\'') {
        query = &query[..pos];
    }
    if query.is_empty() {
        return false;
    }

    // Fast literal candidate (mirrors `PY.cpp:898-901`).
    if query == target {
        return true;
    }

    let mut candidates = Vec::new();
    if mode == 2 {
        prepare_spy(query, &[], None, fuzzy, &mut candidates);
    } else {
        prepare_py(query, &[], true, None, fuzzy, &mut candidates);
        prepare_py(query, &[], false, None, fuzzy, &mut candidates);
    }

    if candidates.is_empty() {
        return false;
    }
    let encoded_target = encode_target(target, fuzzy);
    candidates
        .iter()
        .any(|c| match_candidate(c, &encoded_target))
}

