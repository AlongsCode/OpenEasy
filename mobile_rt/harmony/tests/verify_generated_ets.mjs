#!/usr/bin/env node
/**
 * OpenEasy HarmonyOS NEXT — Strict ArkTS Generated Page Verifier
 *
 * Zero-dependency Node.js static hygiene & import verifier for compiler-generated `.ets` pages
 * targeting `@openeasy/mobile-rt` (HarmonyOS NEXT API 12+).
 *
 * Validates:
 *   1. Strict ArkTS hygiene: ZERO `any`, ZERO `unknown`, ZERO `var` declarations.
 *   2. Pulsr Liquid Glass theme purity: ZERO hardcoded theme hex colors (`#F2F1EE`, `#0E0E10`, etc.);
 *      pages must consume `E主题色板` / `this.当前主题()` tokens.
 *   3. Exact `@openeasy/mobile-rt` import contract: every named symbol imported from
 *      `@openeasy/mobile-rt` MUST exist in `mobile_rt/harmony/Index.ets`.
 *   4. Structural integrity: balanced `{}`, `()`, `[]` delimiters and presence of
 *      `@Entry` + `@Component` (or `@ComponentV2`) + `build(): void`.
 *
 * Usage:
 *   node mobile_rt/harmony/tests/verify_generated_ets.mjs <page.ets> [more.ets ...]
 */

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
export const HARMONY_ROOT = path.resolve(__dirname, '..');
export const DEFAULT_INDEX_PATH = path.join(HARMONY_ROOT, 'Index.ets');
export const DEFAULT_THEME_PATH = path.join(HARMONY_ROOT, 'src', 'main', 'ets', 'ui', 'ETheme.ets');

/**
 * Compute 1-based line and column from a character offset in source text.
 */
function offsetToLineCol(source, offset) {
  let line = 1;
  let lastNl = -1;
  for (let i = 0; i < offset && i < source.length; i++) {
    if (source.charCodeAt(i) === 10) {
      line++;
      lastNl = i;
    }
  }
  return { line, col: offset - lastNl };
}

/**
 * Lightweight zero-dependency ArkTS lexer that strips comments & string contents while
 * preserving exact line numbers and character offsets, collects all string/template
 * literal tokens, and checks balanced `{}` / `()` / `[]` delimiters (including `${...}`).
 */
export function scanArkTs(source) {
  const n = source.length;
  const noComments = new Array(n);
  const codeOnly = new Array(n);
  const stringLiterals = [];
  const delimiterErrors = [];

  // Delimiter stack entries: { char, expected, line, col, isTemplateExpr }
  const delimStack = [];
  // Mode stack: 'code' or 'template'
  const modeStack = ['code'];

  let line = 1;
  let col = 1;
  let i = 0;

  function emit(idx, ncChar, coChar) {
    noComments[idx] = ncChar;
    codeOnly[idx] = coChar;
  }

  function advanceChar() {
    const ch = source[i];
    if (ch === '\n') {
      line++;
      col = 1;
    } else {
      col++;
    }
    i++;
    return ch;
  }

  function prevSignificantChar(idx) {
    for (let k = idx - 1; k >= 0; k--) {
      const ch = codeOnly[k];
      if (ch && ch !== ' ' && ch !== '\t' && ch !== '\r' && ch !== '\n') {
        return ch;
      }
    }
    return '';
  }

  while (i < n) {
    const mode = modeStack[modeStack.length - 1];
    const ch = source[i];
    const next = i + 1 < n ? source[i + 1] : '';

    if (mode === 'template') {
      const segStartLine = line;
      const segStartCol = col;
      let segValue = '';
      while (i < n) {
        const c = source[i];
        const nx = i + 1 < n ? source[i + 1] : '';
        if (c === '\\' && i + 1 < n) {
          emit(i, c, ' ');
          segValue += c;
          advanceChar();
          const esc = source[i];
          emit(i, esc, esc === '\n' ? '\n' : ' ');
          segValue += esc;
          advanceChar();
          continue;
        }
        if (c === '`') {
          if (segValue.length > 0) {
            stringLiterals.push({
              value: segValue,
              quote: '`',
              line: segStartLine,
              col: segStartCol
            });
          }
          emit(i, c, c);
          advanceChar();
          modeStack.pop();
          break;
        }
        if (c === '$' && nx === '{') {
          if (segValue.length > 0) {
            stringLiterals.push({
              value: segValue,
              quote: '`',
              line: segStartLine,
              col: segStartCol
            });
          }
          const openLine = line;
          const openCol = col;
          emit(i, c, ' ');
          advanceChar();
          emit(i, nx, '{');
          advanceChar();
          delimStack.push({
            char: '${',
            expected: '}',
            line: openLine,
            col: openCol,
            isTemplateExpr: true
          });
          modeStack.push('code');
          break;
        }
        emit(i, c, c === '\n' ? '\n' : ' ');
        segValue += c;
        advanceChar();
      }
      continue;
    }

    // Single-line comment
    if (ch === '/' && next === '/') {
      while (i < n && source[i] !== '\n') {
        emit(i, ' ', ' ');
        advanceChar();
      }
      continue;
    }

    // Multi-line comment
    if (ch === '/' && next === '*') {
      emit(i, ' ', ' ');
      advanceChar();
      emit(i, ' ', ' ');
      advanceChar();
      let closed = false;
      while (i < n) {
        if (source[i] === '*' && i + 1 < n && source[i + 1] === '/') {
          emit(i, ' ', ' ');
          advanceChar();
          emit(i, ' ', ' ');
          advanceChar();
          closed = true;
          break;
        }
        const c = source[i];
        emit(i, c === '\n' ? '\n' : ' ', c === '\n' ? '\n' : ' ');
        advanceChar();
      }
      if (!closed) {
        delimiterErrors.push(`Line ${line}: Unterminated block comment '/*'`);
      }
      continue;
    }

    // Single or double quoted string
    if (ch === "'" || ch === '"') {
      const quote = ch;
      const startLine = line;
      const startCol = col;
      let val = '';
      emit(i, ch, ch);
      advanceChar();
      let closed = false;
      while (i < n) {
        const c = source[i];
        if (c === '\\' && i + 1 < n) {
          emit(i, c, ' ');
          val += c;
          advanceChar();
          const esc = source[i];
          emit(i, esc, esc === '\n' ? '\n' : ' ');
          val += esc;
          advanceChar();
          continue;
        }
        if (c === quote) {
          emit(i, c, c);
          advanceChar();
          closed = true;
          break;
        }
        if (c === '\n') {
          emit(i, '\n', '\n');
          advanceChar();
          break;
        }
        emit(i, c, ' ');
        val += c;
        advanceChar();
      }
      if (!closed) {
        delimiterErrors.push(`Line ${startLine}:${startCol}: Unterminated string literal`);
      }
      stringLiterals.push({ value: val, quote, line: startLine, col: startCol });
      continue;
    }

    // Template literal start
    if (ch === '`') {
      emit(i, ch, ch);
      advanceChar();
      modeStack.push('template');
      continue;
    }

    // Regex literal heuristic (only when '/' cannot be division)
    if (ch === '/') {
      const prev = prevSignificantChar(i);
      const canStartRegex =
        prev === '' ||
        '=(:,[!&|?{};~+-*^%<>'.includes(prev);
      if (canStartRegex) {
        let j = i + 1;
        let inClass = false;
        let validRegex = false;
        while (j < n) {
          const rc = source[j];
          if (rc === '\n') break;
          if (rc === '\\') {
            j += 2;
            continue;
          }
          if (rc === '[') {
            inClass = true;
          } else if (rc === ']') {
            inClass = false;
          } else if (rc === '/' && !inClass) {
            validRegex = true;
            j++;
            while (j < n && /[a-z]/i.test(source[j])) {
              j++;
            }
            break;
          }
          j++;
        }
        if (validRegex) {
          while (i < j) {
            emit(i, source[i], ' ');
            advanceChar();
          }
          continue;
        }
      }
    }

    // Delimiters
    if (ch === '{' || ch === '(' || ch === '[') {
      const expected = ch === '{' ? '}' : ch === '(' ? ')' : ']';
      delimStack.push({ char: ch, expected, line, col, isTemplateExpr: false });
    } else if (ch === '}' || ch === ')' || ch === ']') {
      if (delimStack.length === 0) {
        delimiterErrors.push(`Line ${line}:${col}: Unexpected closing '${ch}' with no matching opener`);
      } else {
        const top = delimStack[delimStack.length - 1];
        if (top.expected !== ch) {
          delimiterErrors.push(
            `Line ${line}:${col}: Mismatched delimiter '${ch}', expected '${top.expected}' to close '${top.char}' opened at line ${top.line}:${top.col}`
          );
        } else {
          delimStack.pop();
          if (top.isTemplateExpr && modeStack.length > 1) {
            modeStack.pop();
          }
        }
      }
    }

    emit(i, ch, ch);
    advanceChar();
  }

  for (const unclosed of delimStack) {
    delimiterErrors.push(
      `Line ${unclosed.line}:${unclosed.col}: Unclosed '${unclosed.char}' (expected '${unclosed.expected}')`
    );
  }
  if (modeStack.length > 1) {
    delimiterErrors.push(`Line ${line}: Unterminated template literal`);
  }

  return {
    codeWithoutComments: noComments.join(''),
    codeOnly: codeOnly.join(''),
    stringLiterals,
    delimiterErrors
  };
}

/**
 * Extract all named symbols exported by `mobile_rt/harmony/Index.ets`.
 */
export function getRuntimeExports(indexPath = DEFAULT_INDEX_PATH) {
  const src = fs.readFileSync(indexPath, 'utf8');
  const { codeWithoutComments } = scanArkTs(src);
  const exportsSet = new Set();

  // Re-export / export list blocks: `export { A, B as C } from '...'`
  const blockRe = /export\s+(?:type\s+)?\{([^}]*)\}/g;
  let m;
  while ((m = blockRe.exec(codeWithoutComments)) !== null) {
    const items = m[1].split(',');
    for (const rawItem of items) {
      const cleaned = rawItem.replace(/^\s*type\s+/, '').trim();
      if (!cleaned) continue;
      const asMatch = /^([^\s]+)\s+as\s+([^\s]+)$/.exec(cleaned);
      if (asMatch) {
        exportsSet.add(asMatch[2]);
      } else {
        exportsSet.add(cleaned);
      }
    }
  }

  // Direct exports: `export const/function/class/interface/type/enum/struct Foo`
  const directRe =
    /export\s+(?:declare\s+)?(?:const|let|function|class|interface|type|enum|struct)\s+([\u4e00-\u9fffA-Za-z_$][\u4e00-\u9fffA-Za-z0-9_$]*)/g;
  while ((m = directRe.exec(codeWithoutComments)) !== null) {
    exportsSet.add(m[1]);
  }

  return exportsSet;
}

/**
 * Dynamically extract all Pulsr theme hex color tokens from `ETheme.ets`
 * (both `#AARRGGBB` and 6-digit `#RRGGBB` forms, uppercase).
 */
export function getThemeHexTokens(themePath = DEFAULT_THEME_PATH) {
  const hexSet = new Set([
    '#F2F1EE',
    '#FFF2F1EE',
    '#0E0E10',
    '#FF0E0E10'
  ]);
  if (!fs.existsSync(themePath)) {
    return hexSet;
  }
  const src = fs.readFileSync(themePath, 'utf8');
  const tokenRe = /'#([0-9A-Fa-f]{8})'/g;
  let m;
  while ((m = tokenRe.exec(src)) !== null) {
    const argb = m[1].toUpperCase();
    hexSet.add(`#${argb}`);
    const rgb = argb.slice(2);
    // Avoid adding trivial #000000 / #FFFFFF as substring traps inside prose,
    // while keeping all distinctive Pulsr surface/canvas/accent hex tokens.
    if (rgb !== '000000' && rgb !== 'FFFFFF') {
      hexSet.add(`#${rgb}`);
    }
  }
  return hexSet;
}

/**
 * Check strict ArkTS hygiene (0 `any`, 0 `unknown`, 0 `var`, 0 `for..in`, balanced delimiters)
 * on any `.ets` source file (library module OR compiler-generated page).
 */
export function verifyArkTsHygiene(source, fileLabel = '<memory>') {
  const scan = scanArkTs(source);
  const errors = [];

  // 1. Zero `any`
  const anyRe = /(?::\s*any\b|\bas\s+any\b|[<,|&]\s*any\b|\bany\s*\[\s*\]|\bany\s*[>,|&])/g;
  let m;
  while ((m = anyRe.exec(scan.codeOnly)) !== null) {
    const { line, col } = offsetToLineCol(source, m.index);
    errors.push(`${fileLabel}:${line}:${col}: Forbidden 'any' type in strict ArkTS (${m[0].trim()})`);
  }

  // 2. Zero `unknown`
  const unknownRe =
    /(?::\s*unknown\b|\bas\s+unknown\b|[<,|&]\s*unknown\b|\bunknown\s*\[\s*\]|\bunknown\s*[>,|&])/g;
  while ((m = unknownRe.exec(scan.codeOnly)) !== null) {
    const { line, col } = offsetToLineCol(source, m.index);
    errors.push(
      `${fileLabel}:${line}:${col}: Forbidden 'unknown' type in strict ArkTS (${m[0].trim()})`
    );
  }

  // 3. Zero `var`
  const varRe = /(?:^|[;{}\s(])(var)\s+(?=[\u4e00-\u9fffA-Za-z_${[])/gm;
  while ((m = varRe.exec(scan.codeOnly)) !== null) {
    const varOffset = m.index + m[0].indexOf(m[1]);
    const { line, col } = offsetToLineCol(source, varOffset);
    errors.push(
      `${fileLabel}:${line}:${col}: Forbidden 'var' declaration in strict ArkTS; use 'let' or 'const'`
    );
  }

  // 4. Zero `for..in`
  const forInRe = /\bfor\s*\([^)]*\bin\b/g;
  while ((m = forInRe.exec(scan.codeOnly)) !== null) {
    const { line, col } = offsetToLineCol(source, m.index);
    errors.push(
      `${fileLabel}:${line}:${col}: Forbidden 'for..in' loop in strict ArkTS; use indexed 'for' or 'for..of'`
    );
  }

  // 5. Balanced braces / parens / brackets
  for (const err of scan.delimiterErrors) {
    errors.push(`${fileLabel}: ${err}`);
  }

  return {
    ok: errors.length === 0,
    errors,
    scan
  };
}

/**
 * Full static verifier for a compiler-generated HarmonyOS NEXT `.ets` page.
 */
export function verifyGeneratedEtsSource(source, fileLabel = '<memory>', options = {}) {
  const indexPath = options.indexPath || DEFAULT_INDEX_PATH;
  const themePath = options.themePath || DEFAULT_THEME_PATH;

  const runtimeExports = options.runtimeExports || getRuntimeExports(indexPath);
  const themeHexTokens = options.themeHexTokens || getThemeHexTokens(themePath);

  const hygiene = verifyArkTsHygiene(source, fileLabel);
  const errors = [...hygiene.errors];
  const { codeWithoutComments, codeOnly, stringLiterals } = hygiene.scan;

  // Check 2: Zero hardcoded theme hex colors in generated page code
  const standaloneHexRe = /^#(?:[0-9A-Fa-f]{3}|[0-9A-Fa-f]{4}|[0-9A-Fa-f]{6}|[0-9A-Fa-f]{8})$/;
  const embeddedHexRe = /#(?:[0-9A-Fa-f]{8}|[0-9A-Fa-f]{6})(?![0-9A-Fa-f])/g;

  for (const lit of stringLiterals) {
    const trimmed = lit.value.trim();
    if (standaloneHexRe.test(trimmed)) {
      errors.push(
        `${fileLabel}:${lit.line}:${lit.col}: Hardcoded hex color '${trimmed}' forbidden in generated page; use E主题色板 / this.当前主题() tokens`
      );
      continue;
    }
    let hm;
    embeddedHexRe.lastIndex = 0;
    while ((hm = embeddedHexRe.exec(lit.value)) !== null) {
      const upper = hm[0].toUpperCase();
      if (themeHexTokens.has(upper)) {
        errors.push(
          `${fileLabel}:${lit.line}:${lit.col}: Hardcoded Pulsr theme hex color '${hm[0]}' forbidden in generated page; use E主题色板 / this.当前主题() tokens`
        );
      }
    }
  }

  // Also reject numeric theme hex literals (e.g. `0xFFF2F1EE`, `0x0E0E10`)
  const numHexRe = /\b0[xX]([0-9A-Fa-f]{6}|[0-9A-Fa-f]{8})\b/g;
  let nm;
  while ((nm = numHexRe.exec(codeOnly)) !== null) {
    const upper = `#${nm[1].toUpperCase()}`;
    if (themeHexTokens.has(upper)) {
      const { line, col } = offsetToLineCol(source, nm.index);
      errors.push(
        `${fileLabel}:${line}:${col}: Hardcoded numeric theme hex color '${nm[0]}' forbidden; use E主题色板 / this.当前主题() tokens`
      );
    }
  }

  // Check 3: Every named symbol imported from `@openeasy/mobile-rt` must exist in `Index.ets`
  const importRe =
    /import\s+(?:type\s+)?(\{[^}]*\}|\*\s+as\s+[\u4e00-\u9fffA-Za-z_$][\u4e00-\u9fffA-Za-z0-9_$]*|[\u4e00-\u9fffA-Za-z_$][\u4e00-\u9fffA-Za-z0-9_$]*(?:\s*,\s*\{[^}]*\})?)\s+from\s+['"]([^'"]+)['"]/g;
  const importedRuntimeSymbols = [];
  let im;
  while ((im = importRe.exec(codeWithoutComments)) !== null) {
    const clause = im[1].trim();
    const specifier = im[2];
    if (specifier !== '@openeasy/mobile-rt') {
      continue;
    }
    const { line } = offsetToLineCol(source, im.index);

    if (clause.startsWith('*')) {
      continue;
    }

    const braceStart = clause.indexOf('{');
    const braceEnd = clause.lastIndexOf('}');
    if (braceStart === -1) {
      errors.push(
        `${fileLabel}:${line}: Default import '${clause}' from '@openeasy/mobile-rt' is invalid; use named imports from Index.ets`
      );
      continue;
    }
    if (braceStart > 0) {
      const defaultPart = clause.slice(0, braceStart).replace(/,\s*$/, '').trim();
      if (defaultPart.length > 0) {
        errors.push(
          `${fileLabel}:${line}: Default import '${defaultPart}' from '@openeasy/mobile-rt' is invalid; Index.ets only provides named exports`
        );
      }
    }

    const inner = clause.slice(braceStart + 1, braceEnd);
    const parts = inner.split(',');
    for (const rawSpec of parts) {
      const cleaned = rawSpec.replace(/^\s*type\s+/, '').trim();
      if (!cleaned) continue;
      const asMatch = /^([^\s]+)\s+as\s+([^\s]+)$/.exec(cleaned);
      const importedName = asMatch ? asMatch[1] : cleaned;
      importedRuntimeSymbols.push(importedName);
      if (!runtimeExports.has(importedName)) {
        errors.push(
          `${fileLabel}:${line}: Unknown import '${importedName}' from '@openeasy/mobile-rt' (not exported by mobile_rt/harmony/Index.ets)`
        );
      }
    }
  }

  // Check 4: Presence of single `@Entry`, `@Component`/`@ComponentV2` structs, and typed `build(): void`
  const entryMatches =
    codeOnly.match(/(?:^|[^\w$])@Entry(?:\s*\([^)]*\))?(?=[\s\r\n]|$)/g) || [];
  const componentMatches =
    codeOnly.match(/(?:^|[^\w$])@Component(?:V2)?(?:\s*\([^)]*\))?(?=[\s\r\n]|$)/g) || [];
  const typedBuildMatches = codeOnly.match(/\bbuild\s*\(\s*\)\s*:\s*void\s*\{/g) || [];

  if (entryMatches.length === 0) {
    errors.push(`${fileLabel}: Missing required '@Entry' page decorator`);
  } else if (entryMatches.length > 1) {
    errors.push(
      `${fileLabel}: Found ${entryMatches.length} '@Entry' decorators; HarmonyOS ArkUI allows at most one '@Entry' per .ets file`
    );
  }
  if (componentMatches.length === 0) {
    errors.push(`${fileLabel}: Missing required '@Component' (or '@ComponentV2') struct decorator`);
  }

  const untypedBuildRe = /\bbuild\s*\(\s*\)\s*\{/g;
  let ubm;
  let untypedBuildCount = 0;
  while ((ubm = untypedBuildRe.exec(codeOnly)) !== null) {
    untypedBuildCount++;
    const { line, col } = offsetToLineCol(source, ubm.index);
    errors.push(
      `${fileLabel}:${line}:${col}: Found 'build() {' without explicit return type; strict ArkTS requires 'build(): void {'`
    );
  }

  if (typedBuildMatches.length === 0 && untypedBuildCount === 0) {
    errors.push(`${fileLabel}: Missing required 'build(): void' method`);
  } else if (
    componentMatches.length > 0 &&
    typedBuildMatches.length + untypedBuildCount < componentMatches.length
  ) {
    errors.push(
      `${fileLabel}: Found ${componentMatches.length} '@Component' structs but only ${typedBuildMatches.length} 'build(): void' method(s)`
    );
  }

  const hasForEach = /\bForEach\s*\(/.test(codeOnly);
  const hasPageStack =
    /(?:^|[^\u4e00-\u9fffA-Za-z0-9_$])页面栈(?![\u4e00-\u9fffA-Za-z0-9_$])/.test(codeOnly);

  return {
    ok: errors.length === 0,
    errors,
    stats: {
      importedRuntimeSymbols: importedRuntimeSymbols.length,
      availableRuntimeExports: runtimeExports.size,
      componentStructCount: componentMatches.length,
      entryCount: entryMatches.length,
      buildMethodCount: typedBuildMatches.length,
      hasForEach,
      hasPageStack
    }
  };
}

/**
 * Read a `.ets` file from disk and run full generated-page verification.
 */
export function verifyGeneratedEtsFile(filePath, options = {}) {
  const resolved = path.resolve(filePath);
  if (!fs.existsSync(resolved)) {
    return {
      ok: false,
      errors: [`File not found: ${resolved}`],
      stats: { importedRuntimeSymbols: 0, availableRuntimeExports: 0 }
    };
  }
  const source = fs.readFileSync(resolved, 'utf8');
  return verifyGeneratedEtsSource(source, filePath, options);
}

function runCli() {
  const args = process.argv.slice(2);
  const jsonOutput = args.includes('--json');
  const targets = args.filter((arg) => !arg.startsWith('--'));

  if (targets.length === 0) {
    console.error(
      'Usage: node mobile_rt/harmony/tests/verify_generated_ets.mjs <path-to-page.ets> [more.ets ...] [--json]'
    );
    process.exit(1);
  }

  const runtimeExports = getRuntimeExports();
  const themeHexTokens = getThemeHexTokens();
  let allPassed = true;
  const results = [];

  for (const target of targets) {
    const res = verifyGeneratedEtsFile(target, { runtimeExports, themeHexTokens });
    results.push({ file: target, ...res });
    if (!res.ok) {
      allPassed = false;
    }
    if (!jsonOutput) {
      if (res.ok) {
        console.log(
          `[PASS] ${target} (${res.stats.importedRuntimeSymbols} @openeasy/mobile-rt imports verified against ${res.stats.availableRuntimeExports} exports)`
        );
      } else {
        console.error(`[FAIL] ${target}`);
        for (const err of res.errors) {
          console.error(`       - ${err}`);
        }
      }
    }
  }

  if (jsonOutput) {
    console.log(JSON.stringify({ ok: allPassed, results }, null, 2));
  }

  if (!allPassed) {
    process.exitCode = 1;
  }
}

// Run CLI only when executed directly (allows importing helpers from `verify_core.mjs`)
if (process.argv[1] && path.resolve(process.argv[1]) === path.resolve(__filename)) {
  runCli();
}
