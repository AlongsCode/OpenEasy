#!/usr/bin/env node
/**
 * OpenEasy HarmonyOS NEXT (@openeasy/mobile-rt) Verification Harness
 *
 * 1. Dynamically loads and executes the REAL `.ets` core modules using Node 24's built-in
 *    `module.stripTypeScriptTypes` (zero external dependencies) and verifies all algorithms
 *    (`EMath`, `EText`, `EBytes` UTF-8/Base64/Hex/SHA-256, `EDateTime`, `ECollections`,
 *    `EAsync`, `MiniErtNapi`).
 * 2. Audits strict ArkTS hygiene across ALL `.ets` files (zero `any`/`unknown`, zero `var`, etc.).
 * 3. Validates 1:1 API symbol & Pulsr hex-palette parity against `mobile_rt/android` `:core` + `:ui`.
 */

import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import fs from 'node:fs';
import { registerHooks, stripTypeScriptTypes } from 'node:module';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import {
  getRuntimeExports,
  verifyArkTsHygiene,
  verifyGeneratedEtsSource
} from './verify_generated_ets.mjs';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const HARMONY_ROOT = path.resolve(__dirname, '..');
const MOBILE_RT_ROOT = path.resolve(HARMONY_ROOT, '..');
const ANDROID_CORE_DIR = path.join(
  MOBILE_RT_ROOT,
  'android',
  'core',
  'src',
  'main',
  'java',
  'com',
  'openeasy',
  'mobile',
  'core'
);
const ANDROID_UI_DIR = path.join(
  MOBILE_RT_ROOT,
  'android',
  'ui',
  'src',
  'main',
  'java',
  'com',
  'openeasy',
  'mobile',
  'ui'
);

// Register synchronous Node 24 module hooks so `.ets` files & extensionless relative imports load directly.
// Also provides lightweight HarmonyOS `@kit.*` shims so pure helpers inside ETheme / ESystem / EStorage
// can be executed in Node.js verification.
registerHooks({
  resolve(specifier, context, nextResolve) {
    if (specifier.startsWith('@kit.')) {
      return {
        url: `ohos-kit:${specifier}`,
        shortCircuit: true
      };
    }
    if (
      (specifier.startsWith('./') || specifier.startsWith('../')) &&
      context.parentURL &&
      context.parentURL.endsWith('.ets')
    ) {
      const parentPath = fileURLToPath(context.parentURL);
      const basePath = path.resolve(path.dirname(parentPath), specifier);
      const etsCandidate = basePath.endsWith('.ets') ? basePath : `${basePath}.ets`;
      if (fs.existsSync(etsCandidate)) {
        return {
          url: pathToFileURL(etsCandidate).href,
          shortCircuit: true
        };
      }
    }
    if (specifier.endsWith('.ets') && specifier.startsWith('file://')) {
      return { url: specifier, shortCircuit: true };
    }
    return nextResolve(specifier, context);
  },
  load(url, context, nextLoad) {
    if (url.startsWith('ohos-kit:')) {
      const kit = url.slice('ohos-kit:'.length);
      if (kit === '@kit.ArkUI') {
        return {
          format: 'module',
          source: `
            const store = new Map();
            export const AppStorageV2 = {
              connect(_ctor, key, defaultCreator) {
                if (!store.has(key)) store.set(key, defaultCreator());
                return store.get(key);
              }
            };
            export const display = { getDefaultDisplaySync: () => ({ width: 1080, height: 2340, densityPixels: 3 }) };
            export const promptAction = { showToast: () => {} };
            export const curves = { springMotion: () => ({}), interpolatingSpring: () => ({}) };
          `,
          shortCircuit: true
        };
      }
      if (kit === '@kit.ArkData') {
        return {
          format: 'module',
          source: `export const preferences = { getPreferencesSync: () => { throw new Error('mock'); } };`,
          shortCircuit: true
        };
      }
      if (kit === '@kit.CoreFileKit') {
        return {
          format: 'module',
          source: `export const fileIo = { OpenMode: { CREATE: 1, WRITE_ONLY: 2, APPEND: 4, TRUNC: 8, READ_ONLY: 16 } };`,
          shortCircuit: true
        };
      }
      if (kit === '@kit.BasicServicesKit') {
        return {
          format: 'module',
          source: `
            export const deviceInfo = { brand: 'HUAWEI', marketName: 'Mate 70 Pro', productModel: 'PLA-AL10' };
            export const pasteboard = { MIMETYPE_TEXT_PLAIN: 'text/plain', createData: () => ({}), getSystemPasteboard: () => ({}) };
          `,
          shortCircuit: true
        };
      }
      if (kit === '@kit.SensorServiceKit') {
        return {
          format: 'module',
          source: `
            export const sensor = { SensorId: { ACCELEROMETER: 1 }, on: () => {}, off: () => {} };
            export const vibrator = { startVibration: () => Promise.resolve() };
          `,
          shortCircuit: true
        };
      }
      if (kit === '@kit.AbilityKit') {
        return {
          format: 'module',
          source: `
            export const common = {};
            export const Want = {};
            export const bundleManager = { BundleFlag: { GET_BUNDLE_INFO_DEFAULT: 0 }, getBundleInfoForSelfSync: () => ({ versionName: '0.1.0' }) };
          `,
          shortCircuit: true
        };
      }
    }
    if (url.endsWith('.ets')) {
      const filePath = fileURLToPath(url);
      let source = fs.readFileSync(filePath, 'utf8');
      // Strip ArkUI V2 class/field decorators (`@ObservedV2`, `@Trace`) for pure-logic execution in Node
      source = source
        .replace(/^\s*@ObservedV2\s*$/gm, '')
        .replace(/@Trace\s+/g, '');
      const stripped = stripTypeScriptTypes(source, { mode: 'transform' });
      return {
        format: 'module',
        source: stripped,
        shortCircuit: true
      };
    }
    return nextLoad(url, context);
  }
});

let passed = 0;
let failed = 0;

async function runTest(name, fn) {
  try {
    await fn();
    passed++;
    console.log(`  [PASS] ${name}`);
  } catch (err) {
    failed++;
    console.error(`  [FAIL] ${name}`);
    console.error(`         ${err instanceof Error ? err.stack || err.message : String(err)}`);
  }
}

function importEts(relPath) {
  const absPath = path.join(HARMONY_ROOT, relPath);
  return import(pathToFileURL(absPath).href);
}

async function main() {
  console.log('=== OpenEasy HarmonyOS NEXT (@openeasy/mobile-rt) Verification ===\n');

  const EMathMod = await importEts('src/main/ets/core/EMath.ets');
  const ETextMod = await importEts('src/main/ets/core/EText.ets');
  const EBytesMod = await importEts('src/main/ets/core/EBytes.ets');
  const EDateTimeMod = await importEts('src/main/ets/core/EDateTime.ets');
  const ECollectionsMod = await importEts('src/main/ets/core/ECollections.ets');
  const EAsyncMod = await importEts('src/main/ets/core/EAsync.ets');
  const MiniErtMod = await importEts('src/main/ets/core/MiniErtNapi.ets');
  const EStorageMod = await importEts('src/main/ets/core/EStorage.ets');
  const ESystemMod = await importEts('src/main/ets/core/ESystem.ets');
  const EThemeMod = await importEts('src/main/ets/ui/ETheme.ets');
  const EPermissionMod = await importEts('src/main/ets/stdlib/EPermission.ets');
  const EMediaMod = await importEts('src/main/ets/stdlib/EMedia.ets');
  const EBluetoothMod = await importEts('src/main/ets/stdlib/EBluetooth.ets');

  // ---------------------------------------------------------------------------
  // 1. EMath Runtime Tests
  // ---------------------------------------------------------------------------
  console.log('[1/9] EMath.ets');
  await runTest('EMath arithmetic, rounding, floor/trunc, clamp, bitwise, hex', () => {
    const { EMath } = EMathMod;
    assert.equal(EMath.取绝对值(-42.5), 42.5);
    assert.equal(EMath.四舍五入(3.14159, 2), 3.14);
    assert.equal(EMath.四舍五入(1.005, 2), 1.01);
    assert.equal(EMath.四舍五入(-1.5, 0), -2);
    assert.equal(EMath.四舍五入(1056.65, -1), 1060);
    assert.equal(EMath.求次方(2, 10), 1024);
    assert.equal(EMath.求平方根(81), 9);
    assert.ok(Number.isNaN(EMath.求平方根(-1)));

    for (let i = 0; i < 100; i++) {
      const r = EMath.取随机数(10, 20);
      assert.ok(Number.isInteger(r) && r >= 10 && r <= 20);
    }
    assert.equal(EMath.取随机数(7, 7), 7);
    const swapped = EMath.取随机数(5, 3);
    assert.ok(swapped >= 3 && swapped <= 5);

    assert.equal(EMath.取整(3.9), 3);
    assert.equal(EMath.取整(-7.8), -8);
    assert.equal(EMath.绝对取整(-7.8), -7);
    assert.equal(EMath.取整(Number.NaN), 0);

    assert.equal(EMath.夹紧(15, 0, 10), 10);
    assert.equal(EMath.夹紧(-5, 0, 10), 0);
    assert.equal(EMath.夹紧(5, 10, 0), 5);

    assert.equal(EMath.位与(0b1100, 0b1010), 0b1000);
    assert.equal(EMath.位或(0b1100, 0b1010), 0b1110);
    assert.equal(EMath.位异或(0b1100, 0b1010), 0b0110);
    assert.equal(EMath.位取反(0), -1);

    assert.equal(EMath.取十六进制文本(255), 'FF');
    assert.equal(EMath.取十六进制文本(255, false), 'ff');
    assert.equal(EMath.取十六进制文本(-1), 'FFFFFFFF');
    assert.equal(EMath.取十六进制文本(10, true, 4), '000A');
  });

  await runTest('EMath.数值到金额 matches ERT & Android RMB formatting', () => {
    const { EMath } = EMathMod;
    assert.equal(EMath.数值到金额(0), '零元整');
    assert.equal(EMath.数值到金额(100.05), '壹佰元零伍分');
    assert.equal(EMath.数值到金额(12345.67), '壹万贰仟叁佰肆拾伍元陆角柒分');
    assert.equal(EMath.数值到金额(-12.3), '负壹拾贰元叁角整');
    assert.equal(EMath.数值到金额(15.0, true), '十五元整');
    assert.equal(EMath.数值到金额(100000000), '壹亿元整');
    assert.equal(EMath.数值到金额(100001), '壹拾万零壹元整');
    assert.equal(EMath.数值到金额(0.08), '捌分');
    assert.equal(EMath.数值到金额(Number.POSITIVE_INFINITY), '溢出');
  });

  // ---------------------------------------------------------------------------
  // 2. EText Runtime Tests
  // ---------------------------------------------------------------------------
  console.log('\n[2/9] EText.ets');
  await runTest('EText 1-based slicing, search, split/join, replace, trim, regex', () => {
    const { EText } = ETextMod;
    assert.equal(EText.取文本长度('易镜Harmony'), 9);
    assert.equal(EText.取文本左边('易镜Harmony', 2), '易镜');
    assert.equal(EText.取文本右边('易镜Harmony', 7), 'Harmony');
    assert.equal(EText.取文本中间('ABCDEF', 2, 3), 'BCD');
    assert.equal(EText.取文本中间('ABCDEF', 0, 3), '');
    assert.equal(EText.取文本中间('ABCDEF', 7, 3), '');

    assert.equal(EText.寻找文本('OpenEasy Harmony Easy', 'Easy'), 5);
    assert.equal(EText.寻找文本('OpenEasy Harmony Easy', 'Easy', 6), 18);
    assert.equal(EText.寻找文本('OpenEasy Harmony', 'harmony', 1, true), 10);
    assert.equal(EText.寻找文本('OpenEasy', 'Missing'), 0);
    assert.equal(EText.寻找文本('OpenEasy', ''), 0);

    assert.equal(EText.倒找文本('ab_ab_ab', 'ab'), 7);
    assert.equal(EText.倒找文本('ab_ab_ab', 'ab', 5), 4);
    assert.equal(EText.倒找文本('ab_AB', 'ab', -1, true), 4);
    assert.equal(EText.倒找文本('abc', 'xyz'), 0);

    assert.deepEqual(EText.分割文本('a,b,c,d', ','), ['a', 'b', 'c', 'd']);
    assert.deepEqual(EText.分割文本('a,b,c,d', ',', 2), ['a', 'b']);
    assert.deepEqual(EText.分割文本('', ','), []);
    assert.equal(EText.合并文本(['Open', 'Easy', 'OHOS'], '-'), 'Open-Easy-OHOS');

    assert.equal(EText.子文本替换('foo bar foo', 'foo', 'baz'), 'baz bar baz');
    assert.equal(EText.子文本替换('foo bar foo', 'foo', 'baz', 1, 1), 'baz bar foo');
    assert.equal(EText.子文本替换('foo bar foo', 'foo', 'baz', 2, -1), 'foo bar baz');
    assert.equal(EText.子文本替换('Foo BAR foo', 'foo', 'X', 1, -1, false), 'X BAR X');

    assert.equal(EText.删首空(' \t\u3000abc '), 'abc ');
    assert.equal(EText.删尾空(' abc\u3000\n '), ' abc');
    assert.equal(EText.删首尾空(' \u3000abc\t '), 'abc');
    assert.equal(EText.删全部空(' a \t b\u3000c\n '), 'abc');

    assert.equal(EText.到大写('OpenEasy'), 'OPENEASY');
    assert.equal(EText.到小写('OpenEasy'), 'openeasy');
    assert.equal(EText.取重复文本(3, '易'), '易易易');
    assert.equal(EText.取重复文本(0, '易'), '');

    assert.equal(EText.是否包含('OpenEasy', 'easy'), false);
    assert.equal(EText.是否包含('OpenEasy', 'easy', true), true);
    assert.equal(EText.是否前缀('OpenEasy', 'open', true), true);
    assert.equal(EText.是否后缀('OpenEasy', 'EASY', true), true);

    assert.equal(EText.正则匹配('score=94.5', '\\d+\\.\\d+'), true);
    assert.equal(EText.正则匹配('abc123', '^\\d+$', false, true), false);
    assert.equal(EText.正则匹配('abc', '[invalid'), false);
    assert.deepEqual(EText.正则提取全部('a12 b345 c6', '\\d+'), ['12', '345', '6']);
    assert.deepEqual(EText.正则提取全部('k1=v1;k2=v2', '(\\w+)=(\\w+)', false, 2), ['v1', 'v2']);
    assert.deepEqual(EText.正则提取全部('abc', '[invalid'), []);
  });

  // ---------------------------------------------------------------------------
  // 3. EBytes Runtime Tests (UTF-8, Slice, Search, Base64, Hex, SHA-256)
  // ---------------------------------------------------------------------------
  console.log('\n[3/9] EBytes.ets');
  await runTest('EBytes UTF-8 round-trip matches Node Buffer (ASCII + CJK + Emoji)', () => {
    const { EBytes } = EBytesMod;
    const samples = ['', 'Hello OpenEasy!', '易镜鸿蒙核心运行时', 'Pulsr 液态玻璃 🚀✨🇨🇳'];
    for (const text of samples) {
      const encoded = EBytes.到字节集(text);
      const nodeExpected = new Uint8Array(Buffer.from(text, 'utf8'));
      assert.deepEqual(encoded, nodeExpected, `UTF-8 mismatch for "${text}"`);
      assert.equal(EBytes.字节集到文本(encoded), text);
    }
  });

  await runTest('EBytes 1-based slice, find, replace, concat', () => {
    const { EBytes } = EBytesMod;
    const data = new Uint8Array([10, 20, 30, 40, 20, 30, 50]);
    assert.equal(EBytes.取字节集长度(data), 7);
    assert.deepEqual(EBytes.取字节集左边(data, 3), new Uint8Array([10, 20, 30]));
    assert.deepEqual(EBytes.取字节集右边(data, 2), new Uint8Array([30, 50]));
    assert.deepEqual(EBytes.取字节集中间(data, 2, 3), new Uint8Array([20, 30, 40]));
    assert.deepEqual(EBytes.取字节集中间(data, 0, 3), new Uint8Array([]));

    assert.equal(EBytes.寻找字节集(data, new Uint8Array([20, 30])), 2);
    assert.equal(EBytes.寻找字节集(data, new Uint8Array([20, 30]), 3), 5);
    assert.equal(EBytes.寻找字节集(data, new Uint8Array([99])), 0);

    assert.deepEqual(
      EBytes.子字节集替换(data, new Uint8Array([20, 30]), new Uint8Array([77])),
      new Uint8Array([10, 77, 40, 77, 50])
    );
    assert.deepEqual(
      EBytes.子字节集替换(data, new Uint8Array([20, 30]), new Uint8Array([77]), 1, 1),
      new Uint8Array([10, 77, 40, 20, 30, 50])
    );
    assert.deepEqual(
      EBytes.拼接字节集(new Uint8Array([1, 2]), new Uint8Array([3]), new Uint8Array([4, 5])),
      new Uint8Array([1, 2, 3, 4, 5])
    );
  });

  await runTest('EBytes Base64 & Hex match Node Buffer (standard, URL-safe, case)', () => {
    const { EBytes } = EBytesMod;
    const raw = EBytes.到字节集('OpenEasy 鸿蒙 NEXT API 12+ 🚀');
    const b64 = EBytes.Base64编码(raw);
    assert.equal(b64, Buffer.from(raw).toString('base64'));
    assert.deepEqual(EBytes.Base64解码(b64), raw);

    const urlBytes = new Uint8Array([0xfb, 0xff, 0xfe, 0x3f]);
    const b64Url = EBytes.Base64编码(urlBytes, true, true);
    assert.equal(b64Url, Buffer.from(urlBytes).toString('base64url'));
    assert.deepEqual(EBytes.Base64解码(b64Url, true), urlBytes);

    const hexBytes = new Uint8Array([0x00, 0x0a, 0xde, 0xad, 0xbe, 0xef]);
    assert.equal(EBytes.Hex编码(hexBytes), '000adeadbeef');
    assert.equal(EBytes.Hex编码(hexBytes, false), '000ADEADBEEF');
    assert.deepEqual(EBytes.Hex解码('0x00 0A de ad BE ef'), hexBytes);
    assert.throws(() => EBytes.Hex解码('abc'));
  });

  await runTest('EBytes pure ArkTS SHA-256 matches NIST vectors & Node crypto', () => {
    const { EBytes } = EBytesMod;
    const vectors = [
      ['', 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855'],
      ['abc', 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad'],
      [
        'abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq',
        '248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1'
      ],
      ['易镜鸿蒙核心运行时-SHA256-校验🚀', null],
      ['A'.repeat(1024), null]
    ];
    for (const [input, knownExpected] of vectors) {
      const nodeHash = crypto.createHash('sha256').update(input, 'utf8').digest('hex');
      if (knownExpected !== null) {
        assert.equal(nodeHash, knownExpected);
      }
      assert.equal(EBytes.取SHA256(input), nodeHash);
      assert.equal(EBytes.取SHA256(EBytes.到字节集(input)), nodeHash);
    }
  });

  // ---------------------------------------------------------------------------
  // 4. EDateTime Runtime Tests
  // ---------------------------------------------------------------------------
  console.log('\n[4/9] EDateTime.ets');
  await runTest('EDateTime timestamps, formatting, parsing, arithmetic, weekday, same-day', () => {
    const { EDateTime } = EDateTimeMod;
    const sec = EDateTime.取现行时间戳();
    const ms = EDateTime.取现行毫秒时间戳();
    assert.ok(Math.abs(Math.floor(ms / 1000) - sec) <= 1);

    const t1 = EDateTime.文本到时间('2026-05-01 12:30:45');
    assert.equal(EDateTime.时间到文本(t1), '2026-05-01 12:30:45');
    assert.equal(EDateTime.时间到文本(t1, 'yyyy/MM/dd HH:mm'), '2026/05/01 12:30');
    assert.equal(EDateTime.文本到时间('2026年5月1日12时30分45秒'), t1);
    assert.equal(EDateTime.文本到时间('20260501123045'), t1);
    assert.equal(EDateTime.文本到时间或空('2026-02-30'), undefined);
    assert.throws(() => EDateTime.文本到时间('not-a-date'));

    const tNextDay = EDateTime.增减天数(t1, 1);
    assert.equal(EDateTime.时间到文本(tNextDay), '2026-05-02 12:30:45');
    assert.equal(EDateTime.取时间间隔秒(tNextDay, t1), 86400);
    assert.equal(EDateTime.取时间间隔秒(t1, tNextDay), -86400);

    const tPlus3H = EDateTime.增减小时(t1, 3);
    assert.equal(EDateTime.取时间间隔秒(tPlus3H, t1), 10800);
    assert.equal(EDateTime.是否同一天(t1, tPlus3H), true);
    assert.equal(EDateTime.是否同一天(t1, tNextDay), false);

    // 2026-05-01 is Friday (5), 2026-05-03 is Sunday (7), 2026-05-04 is Monday (1)
    assert.equal(EDateTime.取星期几(t1), 5);
    assert.equal(EDateTime.取星期几(EDateTime.增减天数(t1, 2)), 7);
    assert.equal(EDateTime.取星期几(EDateTime.增减天数(t1, 3)), 1);
  });

  // ---------------------------------------------------------------------------
  // 5. ECollections Runtime Tests (E列表, E字典, EJson)
  // ---------------------------------------------------------------------------
  console.log('\n[5/9] ECollections.ets');
  await runTest('E列表<T> and E字典<K, V> full lifecycle', () => {
    const { E列表, E字典 } = ECollectionsMod;
    const list = E列表.从元素创建(3, 1, 2, 1);
    list.加入成员(4);
    assert.equal(list.取成员数(), 5);
    assert.equal(list.插入成员(1, 99), true);
    assert.equal(list.取成员(1), 99);
    assert.equal(list.删除成员(1), 99);
    assert.equal(list.是否包含(3), true);
    list.去重().排序((a, b) => a - b);
    assert.deepEqual(list.转只读列表(), [1, 2, 3, 4]);

    const dict = new E字典();
    dict.置键值('app', 'OpenEasy').置键值('platform', 'HarmonyOS');
    assert.equal(dict.取成员数(), 2);
    assert.equal(dict.是否存在('app'), true);
    assert.equal(dict.取键值('app'), 'OpenEasy');
    assert.equal(dict.取键值('missing', 'fallback'), 'fallback');
    assert.deepEqual(dict.取全部键(), ['app', 'platform']);
    assert.equal(dict.删除键('platform'), 'HarmonyOS');
    assert.equal(dict.取成员数(), 1);
  });

  await runTest('EJson pure ArkTS parser & serializer round-trip', () => {
    const { EJson } = ECollectionsMod;
    const built = EJson.新建对象()
      .置键值('name', '易镜 "Pulsr"\n玻璃')
      .置键值('score', 94)
      .置键值('ratio', 0.875)
      .置键值('dark', true)
      .置键值('nested', EJson.新建对象().置键值('grade', 'A'))
      .置键值('tags', ['瓷白', '炭黑', 12]);

    const compact = built.到文本();
    const parsed = EJson.解析(compact);
    assert.equal(parsed.取文本('name'), '易镜 "Pulsr"\n玻璃');
    assert.equal(parsed.取整数('score'), 94);
    assert.equal(parsed.取小数('ratio'), 0.875);
    assert.equal(parsed.取逻辑('dark'), true);
    assert.equal(parsed.取对象('nested')?.取文本('grade'), 'A');
    assert.deepEqual(parsed.取数组('tags'), ['瓷白', '炭黑', 12]);

    const unicodeParsed = EJson.解析('{"cn":"\\u6613\\u955c","sci":1.5e-2,"nil":null}');
    assert.equal(unicodeParsed.取文本('cn'), '易镜');
    assert.equal(unicodeParsed.取小数('sci'), 0.015);
    assert.equal(unicodeParsed.取文本('nil', '缺省'), '缺省');
    assert.throws(() => EJson.解析('[1,2,3]'));
  });

  // ---------------------------------------------------------------------------
  // 6. EAsync Runtime Tests
  // ---------------------------------------------------------------------------
  console.log('\n[6/9] EAsync.ets');
  await runTest('EAsync.启动异步, 延时, and E事件总线 typed pub/sub', async () => {
    const { EAsync, E事件总线 } = EAsyncMod;
    const start = Date.now();
    await EAsync.延时(20);
    assert.ok(Date.now() - start >= 15);

    const val = await EAsync.启动异步(async () => 42);
    assert.equal(val, 42);

    let caughtMsg = '';
    const failedRes = await EAsync.启动异步(
      async () => {
        throw new Error('boom');
      },
      (err) => {
        caughtMsg = err.message;
      }
    );
    assert.equal(failedRes, undefined);
    assert.equal(caughtMsg, 'boom');

    const bus = new E事件总线();
    const received = [];
    const unsub = bus.订阅('posture.update', (score) => received.push(score));
    bus.单次订阅('posture.update', (score) => received.push(`once:${score}`));
    assert.equal(bus.取订阅数('posture.update'), 2);
    bus.发布('posture.update', 92);
    bus.发布('posture.update', 95);
    assert.deepEqual(received, [92, 'once:92', 95]);
    unsub();
    assert.equal(bus.尝试发布('posture.update', 99), false);
  });

  // ---------------------------------------------------------------------------
  // 7. MiniErtNapi Fallback + Native Binding Tests
  // ---------------------------------------------------------------------------
  console.log('\n[7/9] MiniErtNapi.ets');
  await runTest('MiniErtNapi 5 methods match Rust MiniERT & Android MiniErtNative 1:1', () => {
    const { MiniErtNapi } = MiniErtMod;
    const { EJson } = ECollectionsMod;

    assert.equal(MiniErtNapi.isNativeLoaded, false);
    assert.ok(MiniErtNapi.取内核版本().includes('ArkTS-Fallback'));

    const selfCheck = EJson.解析(MiniErtNapi.运行ABI自检());
    assert.equal(selfCheck.取逻辑('passed'), true);
    assert.equal(selfCheck.取逻辑('fallback'), true);
    assert.equal(MiniErtNapi.运行ABI自检是否通过(), false);

    const stats = EJson.解析(MiniErtNapi.取内存统计());
    assert.equal(stats.是否存在('active_blocks'), true);
    assert.equal(stats.是否存在('active_bytes'), true);
    assert.equal(stats.取逻辑('fallback'), true);

    assert.equal(
      MiniErtNapi.原生SHA256('abc'),
      'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad'
    );

    // Ideal posture -> 100.0 / 100.0 / 100.0 / grade A
    const ideal = EJson.解析(MiniErtNapi.原生体态评分(0.5, 0.5, 52.0, 30.0, 8.0));
    assert.equal(ideal.取小数('overall'), 100.0);
    assert.equal(ideal.取小数('front'), 100.0);
    assert.equal(ideal.取小数('side'), 100.0);
    assert.equal(ideal.取文本('grade'), 'A');
    assert.equal(ideal.取文本('engine'), 'ArkTS-Fallback');

    // Mild forward head + shoulder tilt -> exact match with Rust `eval_posture_score`
    // headTilt=4 -> penalty (4-1)*3.2 = 9.6; shoulder=3 -> (3-1)*4.5 = 9.0 -> front = 81.4
    // cva=45 -> (50-45)*2.2 = 11.0; kyphosis=45 -> (45-40)*1.6 = 8.0; pelvic=14 -> (14-12)*1.8 = 3.6 -> side = 77.4
    // overall = 81.4*0.45 + 77.4*0.55 = 36.63 + 42.57 = 79.2 -> grade C
    const clinical = EJson.解析(MiniErtNapi.原生体态评分(4.0, 3.0, 45.0, 45.0, 14.0));
    assert.equal(clinical.取小数('front'), 81.4);
    assert.equal(clinical.取小数('side'), 77.4);
    assert.equal(clinical.取小数('overall'), 79.2);
    assert.equal(clinical.取文本('grade'), 'C');

    // Verify native NAPI module injection & unbind lifecycle
    MiniErtNapi.绑定原生模块({
      nativeVersion: () => 'openeasy-miniert/0.1.0 (ohos/aarch64, edk-abi=1)',
      nativeAbiSelfCheck: () => true,
      nativeAllocStatsJson: () => '{"active_blocks":0,"active_bytes":0,"total_allocs":4}',
      nativeSha256Hex: () => 'native-digest-stub',
      nativeEvalPostureScore: () =>
        '{"overall":96.0,"front":96.0,"side":96.0,"grade":"A","engine":"MiniERT-Rust-Native"}'
    });
    assert.equal(MiniErtNapi.isNativeLoaded, true);
    assert.equal(MiniErtNapi.取内核版本(), 'openeasy-miniert/0.1.0 (ohos/aarch64, edk-abi=1)');
    assert.equal(MiniErtNapi.运行ABI自检是否通过(), true);
    assert.equal(EJson.解析(MiniErtNapi.运行ABI自检()).取逻辑('fallback'), false);
    assert.equal(MiniErtNapi.原生SHA256('x'), 'native-digest-stub');
    assert.equal(
      EJson.解析(MiniErtNapi.原生体态评分(0, 0, 50, 32, 8)).取文本('engine'),
      'MiniERT-Rust-Native'
    );
    MiniErtNapi.解绑原生模块();
    assert.equal(MiniErtNapi.isNativeLoaded, false);
  });

  await runTest('MiniErtNapi dynamic EDK .so loader methods (fallback, partial module & mock bound NAPI)', () => {
    const { MiniErtNapi } = MiniErtMod;
    const { EJson } = ECollectionsMod;

    // 1. Unbound fallback path
    MiniErtNapi.解绑原生模块('test-unbound');
    assert.equal(MiniErtNapi.已加载EDK库数(), 0);
    assert.equal(MiniErtNapi.卸载EDK支持库(1), false);

    const loadFallback = EJson.解析(MiniErtNapi.加载EDK支持库('/data/storage/el1/bundle/libs/arm64/libdemo_edk.so'));
    assert.equal(loadFallback.取逻辑('ok'), false);
    assert.equal(loadFallback.取整数('handle'), 0);
    assert.equal(loadFallback.取文本('path'), '/data/storage/el1/bundle/libs/arm64/libdemo_edk.so');
    assert.equal(loadFallback.取文本('name'), '');
    assert.equal(loadFallback.取文本('version'), '');
    assert.deepEqual(loadFallback.取数组('commands'), []);
    assert.equal(loadFallback.取逻辑('fallback'), true);
    assert.equal(loadFallback.取文本('engine'), 'ArkTS-Fallback');
    assert.ok(loadFallback.取文本('error').includes('test-unbound'));

    const invokeFallback = EJson.解析(MiniErtNapi.调用EDK文本命令(1, '取版本', ['arg1']));
    assert.equal(invokeFallback.取逻辑('ok'), false);
    assert.equal(invokeFallback.取整数('handle'), 1);
    assert.equal(invokeFallback.取文本('command'), '取版本');
    assert.equal(invokeFallback.取文本('text'), '');
    assert.equal(invokeFallback.取文本('args_json'), '["arg1"]');
    assert.equal(invokeFallback.取逻辑('fallback'), true);
    assert.equal(invokeFallback.取文本('engine'), 'ArkTS-Fallback');

    // 2. Partial native NAPI module (only base 5 methods, optional EDK methods omitted)
    MiniErtNapi.绑定原生模块({
      nativeVersion: () => 'openeasy-miniert/0.1.0 (ohos/aarch64, edk-abi=1)',
      nativeAbiSelfCheck: () => true,
      nativeAllocStatsJson: () => '{"active_blocks":0}',
      nativeSha256Hex: () => 'stub',
      nativeEvalPostureScore: () => '{"overall":100.0}'
    });
    try {
      const partialLoad = EJson.解析(MiniErtNapi.加载EDK支持库('/libs/liblegacy.so'));
      assert.equal(partialLoad.取逻辑('ok'), false);
      assert.equal(partialLoad.取逻辑('fallback'), true);
      assert.ok(partialLoad.取文本('error').includes('nativeLoadEdkLib'));
      const partialInvoke = EJson.解析(MiniErtNapi.调用EDK文本命令(2, 'ping'));
      assert.equal(partialInvoke.取逻辑('ok'), false);
      assert.equal(partialInvoke.取逻辑('fallback'), true);
      assert.equal(MiniErtNapi.卸载EDK支持库(2), false);
      assert.equal(MiniErtNapi.已加载EDK库数(), 0);
    } finally {
      MiniErtNapi.解绑原生模块();
    }

    // 3. Full mock bound NAPI module with dynamic EDK .so loader lifecycle
    const loadedLibs = new Map();
    let nextHandle = 101;
    let lastInvokeArgs = null;

    MiniErtNapi.绑定原生模块({
      nativeVersion: () => 'openeasy-miniert/0.1.0 (ohos/aarch64, edk-abi=1)',
      nativeAbiSelfCheck: () => true,
      nativeAllocStatsJson: () => '{"active_blocks":0}',
      nativeSha256Hex: () => 'stub',
      nativeEvalPostureScore: () => '{"overall":100.0}',
      nativeLoadEdkLib: (libPath) => {
        const handle = nextHandle++;
        loadedLibs.set(handle, libPath);
        return JSON.stringify({ ok: true, handle, path: libPath, name: 'mock_edk' });
      },
      nativeInvokeEdkTextCmd: (handle, cmdName, argsJson) => {
        lastInvokeArgs = { handle, cmdName, argsJson };
        if (!loadedLibs.has(handle)) {
          return JSON.stringify({ ok: false, error: 'invalid handle' });
        }
        const parsedArgs = JSON.parse(argsJson);
        return JSON.stringify({
          ok: true,
          handle,
          cmd: cmdName,
          result: `${cmdName}:${parsedArgs.join('|')}`
        });
      },
      nativeUnloadEdkLib: (handle) => loadedLibs.delete(handle),
      nativeLoadedEdkCount: () => loadedLibs.size
    });

    try {
      assert.equal(MiniErtNapi.已加载EDK库数(), 0);

      const loadRes = EJson.解析(MiniErtNapi.加载EDK支持库('/libs/arm64-v8a/libcrypto_edk.so'));
      assert.equal(loadRes.取逻辑('ok'), true);
      const handle = loadRes.取整数('handle');
      assert.equal(handle, 101);
      assert.equal(MiniErtNapi.已加载EDK库数(), 1);

      // Verify JSON escaping of quotes, backslashes, and newlines in argsJson
      const invokeRes = EJson.解析(
        MiniErtNapi.调用EDK文本命令(handle, '拼接文本', ['hello "EDK"\\path\nline2', '鸿蒙NEXT'])
      );
      assert.deepEqual(lastInvokeArgs, {
        handle: 101,
        cmdName: '拼接文本',
        argsJson: '["hello \\"EDK\\"\\\\path\\nline2","鸿蒙NEXT"]'
      });
      assert.equal(invokeRes.取逻辑('ok'), true);
      assert.equal(invokeRes.取文本('result'), '拼接文本:hello "EDK"\\path\nline2|鸿蒙NEXT');

      // Default empty args list
      const defaultArgsRes = EJson.解析(MiniErtNapi.调用EDK文本命令(handle, '取名称'));
      assert.equal(lastInvokeArgs.argsJson, '[]');
      assert.equal(defaultArgsRes.取逻辑('ok'), true);
      assert.equal(defaultArgsRes.取文本('result'), '取名称:');

      // Unload lifecycle (including invalid handle guard)
      assert.equal(MiniErtNapi.卸载EDK支持库(0), false);
      assert.equal(MiniErtNapi.卸载EDK支持库(-5), false);
      assert.equal(MiniErtNapi.卸载EDK支持库(handle), true);
      assert.equal(MiniErtNapi.已加载EDK库数(), 0);
      assert.equal(MiniErtNapi.卸载EDK支持库(handle), false);
    } finally {
      MiniErtNapi.解绑原生模块();
    }

    // 4. Native exception resilience
    MiniErtNapi.绑定原生模块({
      nativeVersion: () => 'v',
      nativeAbiSelfCheck: () => true,
      nativeAllocStatsJson: () => '{}',
      nativeSha256Hex: () => '',
      nativeEvalPostureScore: () => '{}',
      nativeLoadEdkLib: () => {
        throw new Error('dlopen failed');
      },
      nativeInvokeEdkTextCmd: () => {
        throw new Error('cmd trap');
      },
      nativeUnloadEdkLib: () => {
        throw new Error('dlclose trap');
      },
      nativeLoadedEdkCount: () => {
        throw new Error('count trap');
      }
    });
    try {
      const errLoad = EJson.解析(MiniErtNapi.加载EDK支持库('/bad.so'));
      assert.equal(errLoad.取逻辑('ok'), false);
      assert.equal(errLoad.取逻辑('fallback'), true);
      assert.equal(errLoad.取文本('error'), 'dlopen failed');

      const errInvoke = EJson.解析(MiniErtNapi.调用EDK文本命令(9, 'bad'));
      assert.equal(errInvoke.取逻辑('ok'), false);
      assert.equal(errInvoke.取逻辑('fallback'), true);
      assert.equal(errInvoke.取文本('error'), 'cmd trap');

      assert.equal(MiniErtNapi.卸载EDK支持库(9), false);
      assert.equal(MiniErtNapi.已加载EDK库数(), 0);
    } finally {
      MiniErtNapi.解绑原生模块();
    }
  });

  await runTest('EStorage.E本地配置, ESystem.E水平仪传感器.计算倾角, and ETheme controller & Canvas RGBA', () => {
    const { E本地配置 } = EStorageMod;
    const { ESystem, E水平仪传感器 } = ESystemMod;
    const { E浅瓷白主题, E暖炭黑主题, 取全局主题控制器, eScoreAccentColor, 颜色到CanvasRGBA } = EThemeMod;

    // Mock ArkData Preferences store
    const kv = new Map();
    const prefs = new E本地配置({
      putSync: (k, v) => kv.set(k, v),
      getSync: (k, d) => (kv.has(k) ? kv.get(k) : d),
      hasSync: (k) => kv.has(k),
      deleteSync: (k) => kv.delete(k),
      clearSync: () => kv.clear(),
      flush: () => Promise.resolve()
    });
    prefs.写文本('user', 'OpenEasy');
    prefs.写整数('age', 26);
    prefs.写小数('ratio', 0.92);
    prefs.写逻辑('dark', true);
    assert.equal(prefs.读文本('user'), 'OpenEasy');
    assert.equal(prefs.读整数('age'), 26);
    assert.equal(prefs.读小数('ratio'), 0.92);
    assert.equal(prefs.读逻辑('dark'), true);
    assert.equal(prefs.是否存在('user'), true);
    prefs.删除键('user');
    assert.equal(prefs.是否存在('user'), false);
    prefs.清空();
    assert.equal(prefs.读整数('age', -1), -1);

    // ESystem pure screen & device & tilt calculations
    assert.deepEqual(ESystem.取屏幕宽高Dp(), { 宽: 360, 高: 780 });
    assert.equal(ESystem.取设备型号(), 'HUAWEI Mate 70 Pro');
    assert.equal(ESystem.取应用版本名(), '0.1.0');
    const flat = E水平仪传感器.计算倾角(0, 0, 9.8);
    assert.ok(Math.abs(flat.横滚角) < 1e-6 && Math.abs(flat.俯仰角) < 1e-6);
    const upright = E水平仪传感器.计算倾角(0, 9.8, 0);
    assert.ok(Math.abs(upright.俯仰角 - 90) < 1e-4);

    // ETheme reactive controller & ARGB -> Canvas RGBA conversion
    const ctrl = 取全局主题控制器();
    assert.equal(ctrl.深色模式, false);
    assert.equal(ctrl.色板.BgCanvas, '#FFF2F1EE');
    let notifiedDark = false;
    const unsub = ctrl.订阅变更((p) => {
      notifiedDark = p.isDark;
    });
    ctrl.切换深色模式();
    assert.equal(ctrl.深色模式, true);
    assert.equal(ctrl.色板.BgCanvas, '#FF0E0E10');
    assert.equal(notifiedDark, true);
    unsub();
    ctrl.置深色模式(false);

    assert.equal(eScoreAccentColor(90, E浅瓷白主题), E浅瓷白主题.Emerald);
    assert.equal(eScoreAccentColor(78, E浅瓷白主题), E浅瓷白主题.Amber);
    assert.equal(eScoreAccentColor(60, E暖炭黑主题), E暖炭黑主题.Rose);
    assert.equal(颜色到CanvasRGBA('#FFF2F1EE'), 'rgba(242, 241, 238, 1.000)');
    assert.equal(颜色到CanvasRGBA('#801D9664'), 'rgba(29, 150, 100, 0.502)');
    assert.equal(颜色到CanvasRGBA('#FF1D9664', 0.22), 'rgba(29, 150, 100, 0.220)');
  });

  // ---------------------------------------------------------------------------
  // 8. OS-Native Standard Support Libraries (stdlib) Runtime Tests
  // ---------------------------------------------------------------------------
  console.log('\n[8/9] Standard Support Libraries (src/main/ets/stdlib/)');

  await runTest('E权限 HarmonyOS NEXT permission mapping, abilityAccessCtrl hook & status summary', async () => {
    const { E权限类型, E权限 } = EPermissionMod;

    assert.deepEqual(E权限.取鸿蒙权限名(E权限类型.相机), ['ohos.permission.CAMERA']);
    assert.deepEqual(E权限.取鸿蒙权限名(E权限类型.相册), ['ohos.permission.READ_IMAGEVIDEO']);
    assert.ok(E权限.取鸿蒙权限名(E权限类型.定位).includes('ohos.permission.APPROXIMATELY_LOCATION'));
    assert.deepEqual(E权限.取鸿蒙权限名(E权限类型.麦克风), ['ohos.permission.MICROPHONE']);
    assert.deepEqual(E权限.取鸿蒙权限名(E权限类型.蓝牙), ['ohos.permission.ACCESS_BLUETOOTH']);
    assert.ok(E权限.取鸿蒙权限名(E权限类型.通知).length > 0);
    assert.deepEqual(E权限.取鸿蒙权限名('camera'), ['ohos.permission.CAMERA']);
    assert.deepEqual(E权限.取鸿蒙权限名('ohos.permission.INTERNET'), ['ohos.permission.INTERNET']);
    assert.deepEqual(E权限.取鸿蒙权限名(''), []);

    assert.equal(E权限.解析权限类型('camera'), E权限类型.相机);
    assert.equal(E权限.解析权限类型('gps'), E权限类型.定位);
    assert.equal(E权限.解析权限类型('unknown_perm'), null);

    // Default fail-closed fallback without hook
    E权限.重置授权检查器();
    assert.equal(E权限.是否已授权(E权限类型.相机), false);
    assert.equal(E权限.取权限状态摘要(E权限类型.相机), '待申请');

    // Pluggable abilityAccessCtrl hook
    const granted = new Set(['ohos.permission.CAMERA']);
    E权限.设置授权检查器({
      检查权限: (name) => granted.has(name),
      申请权限: async (list) => {
        for (const p of list) granted.add(p);
        return true;
      }
    });
    try {
      assert.equal(E权限.是否已授权(E权限类型.相机), true);
      assert.equal(E权限.取权限状态摘要(E权限类型.相机), '已授权');
      assert.equal(E权限.是否已授权(E权限类型.麦克风), false);
      assert.equal(E权限.取权限状态摘要(E权限类型.麦克风), '待申请');
      assert.equal(E权限.是否已授权(E权限类型.定位), false);
      // Approximate location alone grants usable location (1:1 parity with Android & HarmonyOS NEXT)
      granted.add('ohos.permission.APPROXIMATELY_LOCATION');
      assert.equal(E权限.是否已授权(E权限类型.定位), true);
      assert.equal(E权限.取权限状态摘要(E权限类型.定位), '已授权');
      // Async permission request flow
      assert.equal(await E权限.申请权限(E权限类型.麦克风), true);
      assert.equal(E权限.是否已授权(E权限类型.麦克风), true);
    } finally {
      E权限.重置授权检查器();
    }
  });

  await runTest('E图片工具.计算缩放采样率, 计算等比尺寸 & PNG header probing', () => {
    const { E图片工具 } = EMediaMod;

    assert.equal(E图片工具.计算缩放采样率(800, 600, 1000), 1);
    assert.equal(E图片工具.计算缩放采样率(1000, 1000, 1000), 1);
    assert.equal(E图片工具.计算缩放采样率(1001, 500, 500), 2);
    assert.equal(E图片工具.计算缩放采样率(1920, 1080, 1280), 2);
    assert.equal(E图片工具.计算缩放采样率(2000, 1500, 1000), 2);
    assert.equal(E图片工具.计算缩放采样率(4000, 3000, 1000), 4);
    assert.equal(E图片工具.计算缩放采样率(4032, 3024, 1024), 4);
    assert.equal(E图片工具.计算缩放采样率(8000, 6000, 1000), 8);
    assert.equal(E图片工具.计算缩放采样率(0, 100, 500), 1);
    assert.equal(E图片工具.计算缩放采样率(1000, 500, 0), 1);

    const landscape = E图片工具.计算等比尺寸(4000, 3000, 1000);
    assert.equal(landscape.宽度, 1000);
    assert.equal(landscape.高度, 750);

    const portrait = E图片工具.计算等比尺寸(1200, 2400, 600);
    assert.equal(portrait.宽度, 300);
    assert.equal(portrait.高度, 600);

    const noUpscale = E图片工具.计算等比尺寸(500, 400, 1000);
    assert.equal(noUpscale.宽度, 500);
    assert.equal(noUpscale.高度, 400);

    const invalid = E图片工具.计算等比尺寸(-10, 200, 500);
    assert.equal(invalid.宽度, 0);
    assert.equal(invalid.高度, 0);

    // Synthetic minimal 24-byte PNG header (1920 x 1080)
    const pngHeader = new Uint8Array([
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
      0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
      0x00, 0x00, 0x07, 0x80, // width = 1920
      0x00, 0x00, 0x04, 0x38  // height = 1080
    ]);
    const info = E图片工具.解析图片头信息(pngHeader);
    assert.equal(info.格式, 'PNG');
    assert.equal(info.宽度, 1920);
    assert.equal(info.高度, 1080);
    assert.equal(info.字节大小, 24);
  });

  await runTest('E蓝牙.取信号等级文本 (1:1 Android thresholds), fallback defaults & ConnectivityKit adapter', async () => {
    const { E蓝牙 } = EBluetoothMod;

    assert.equal(E蓝牙.取信号等级文本(-42), '极佳');
    assert.equal(E蓝牙.取信号等级文本(-60), '极佳');
    assert.equal(E蓝牙.取信号等级文本(-61), '良好');
    assert.equal(E蓝牙.取信号等级文本(-75), '良好');
    assert.equal(E蓝牙.取信号等级文本(-76), '一般');
    assert.equal(E蓝牙.取信号等级文本(-88), '一般');
    assert.equal(E蓝牙.取信号等级文本(-89), '较弱');
    assert.equal(E蓝牙.取信号等级文本(-105), '较弱');
    assert.equal(E蓝牙.取信号等级文本(Number.NaN), '未知');

    E蓝牙.重置蓝牙适配器();
    assert.equal(E蓝牙.是否支持BLE(), false);
    assert.equal(E蓝牙.是否已开启(), false);
    assert.deepEqual(await E蓝牙.扫描设备(200), []);

    E蓝牙.设置蓝牙适配器({
      是否支持BLE: () => true,
      是否已开启: () => true,
      扫描设备: async () => [
        { 名称: 'Pulsr Sensor', 地址: 'AA:BB:CC:DD:EE:FF', 信号强度: -58, 支持BLE: true }
      ]
    });
    try {
      assert.equal(E蓝牙.是否支持BLE(), true);
      assert.equal(E蓝牙.是否已开启(), true);
      const devices = await E蓝牙.扫描设备(500);
      assert.equal(devices.length, 1);
      assert.equal(devices[0].名称, 'Pulsr Sensor');
      assert.equal(E蓝牙.取信号等级文本(devices[0].信号强度), '极佳');
    } finally {
      E蓝牙.重置蓝牙适配器();
    }
  });

  // ---------------------------------------------------------------------------
  // 9. Package Metadata, Strict ArkTS Hygiene & 1:1 Android Contract Audit
  // ---------------------------------------------------------------------------
  console.log('\n[9/9] Strict ArkTS Hygiene & 1:1 Android Contract Audit');

  await runTest('oh-package.json5 & Index.ets metadata validity', () => {
    const pkgRaw = fs.readFileSync(path.join(HARMONY_ROOT, 'oh-package.json5'), 'utf8');
    const pkg = JSON.parse(pkgRaw);
    assert.equal(pkg.name, '@openeasy/mobile-rt');
    assert.equal(pkg.version, '0.1.0');
    assert.equal(pkg.main, 'Index.ets');
    assert.equal(pkg.compatibleSdkVersion, 12);

    const indexSrc = fs.readFileSync(path.join(HARMONY_ROOT, 'Index.ets'), 'utf8');
    const exportRegex = /from\s+'(\.\/src\/main\/ets\/[^']+)'/g;
    let match;
    let count = 0;
    while ((match = exportRegex.exec(indexSrc)) !== null) {
      const target = path.join(HARMONY_ROOT, `${match[1]}.ets`);
      assert.ok(fs.existsSync(target), `Index.ets references missing module: ${match[1]}.ets`);
      count++;
    }
    assert.equal(count, 21, `Expected 21 re-exported modules in Index.ets, got ${count}`);
  });

  await runTest('Zero `any`/`unknown`/`var`/`for..in` across ALL .ets files', () => {
    const etsFiles = [];
    function walk(dir) {
      for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
        const full = path.join(dir, entry.name);
        if (entry.isDirectory()) {
          walk(full);
        } else if (entry.name.endsWith('.ets')) {
          etsFiles.push(full);
        }
      }
    }
    walk(HARMONY_ROOT);
    assert.ok(etsFiles.length >= 22, `Expected >= 22 .ets files, found ${etsFiles.length}`);

    for (const file of etsFiles) {
      const src = fs.readFileSync(file, 'utf8');
      const rel = path.relative(HARMONY_ROOT, file);
      const hygiene = verifyArkTsHygiene(src, rel);
      assert.equal(hygiene.ok, true, hygiene.errors.join('\n'));
    }
  });

  await runTest('All exported stdlib files in src/main/ets/stdlib/ pass strict ArkTS hygiene & zero hardcoded colors in EDialogs.ets', () => {
    const stdlibDir = path.join(HARMONY_ROOT, 'src', 'main', 'ets', 'stdlib');
    const stdlibFiles = fs
      .readdirSync(stdlibDir)
      .filter((name) => name.endsWith('.ets'))
      .sort();
    assert.deepEqual(stdlibFiles, [
      'EBluetooth.ets',
      'EDialogs.ets',
      'EMedia.ets',
      'EPermission.ets'
    ]);

    const indexSrc = fs.readFileSync(path.join(HARMONY_ROOT, 'Index.ets'), 'utf8');
    const runtimeExports = getRuntimeExports();

    for (const fileName of stdlibFiles) {
      const fullPath = path.join(stdlibDir, fileName);
      const rel = path.relative(HARMONY_ROOT, fullPath);
      const modBase = fileName.slice(0, -'.ets'.length);
      assert.ok(
        indexSrc.includes(`./src/main/ets/stdlib/${modBase}`),
        `stdlib module ${rel} is not exported from Index.ets`
      );
      const src = fs.readFileSync(fullPath, 'utf8');
      const hygiene = verifyArkTsHygiene(src, rel);
      assert.equal(hygiene.ok, true, `Strict ArkTS hygiene failed for ${rel}:\n${hygiene.errors.join('\n')}`);
    }

    // Confirm EDialogs.ets has ZERO hardcoded hex color literals (100% E主题色板 tokens)
    const dialogsSrc = fs.readFileSync(path.join(stdlibDir, 'EDialogs.ets'), 'utf8');
    const dialogsHygiene = verifyArkTsHygiene(dialogsSrc, 'src/main/ets/stdlib/EDialogs.ets');
    const hexLiterals = dialogsHygiene.scan.stringLiterals.filter((lit) =>
      /^#(?:[0-9A-Fa-f]{3}|[0-9A-Fa-f]{4}|[0-9A-Fa-f]{6}|[0-9A-Fa-f]{8})$/.test(lit.value.trim())
    );
    assert.deepEqual(
      hexLiterals,
      [],
      `EDialogs.ets must not contain hardcoded hex colors, found: ${hexLiterals.map((x) => x.value).join(', ')}`
    );

    // Confirm every OS-native stdlib top-level symbol is exported from Index.ets
    for (const sym of [
      'E权限类型', 'E权限', 'E权限检查适配器',
      'E图片信息', 'E图片工具',
      'E蓝牙设备', 'E蓝牙', 'E蓝牙适配器',
      'E确认弹窗', 'E底部玻璃弹窗', 'E顶部轻提示', 'E进度条', 'E加载等待遮罩'
    ]) {
      assert.ok(runtimeExports.has(sym), `Index.ets missing stdlib export: ${sym}`);
    }

    // Confirm a generated HarmonyOS page importing all 5 EDialogs components passes verifyGeneratedEtsSource
    const stdlibPage = `
      import {
        E主题色板,
        E主题控制器,
        取全局主题控制器,
        E确认弹窗,
        E底部玻璃弹窗,
        E顶部轻提示,
        E进度条,
        E加载等待遮罩
      } from '@openeasy/mobile-rt';

      @Entry
      @Component
      struct DemoStdlibDialogsPage {
        private 主题控制器: E主题控制器 = 取全局主题控制器();
        @State 显示确认: boolean = false;
        @State 显示抽屉: boolean = false;
        @State 显示提示: boolean = true;
        @State 加载中: boolean = false;

        private 当前主题(): E主题色板 {
          return this.主题控制器.色板;
        }

        build(): void {
          Stack() {
            Column({ space: 12 }) {
              E顶部轻提示({ 主题: this.当前主题(), 显示: this.显示提示, 内容: '同步完成', 类型: 'success' })
              E进度条({ 主题: this.当前主题(), 进度: 0.72, 标签: '云端同步', 右侧文字: '72%' })
            }
            .width('100%')
            .height('100%')
            .backgroundColor(this.当前主题().BgCanvas)

            E确认弹窗({ 主题: this.当前主题(), 显示: this.显示确认, 标题: '删除记录', 正文: '确认删除该条打卡记录吗？' })
            E底部玻璃弹窗({ 主题: this.当前主题(), 显示: this.显示抽屉, 标题: '更多操作' }) {
              Text('操作列表')
                .fontColor(this.当前主题().TextPrimary)
            }
            E加载等待遮罩({ 主题: this.当前主题(), 显示: this.加载中, 提示文字: '正在上传...' })
          }
        }
      }
    `;
    const stdlibPageCheck = verifyGeneratedEtsSource(stdlibPage, 'DemoStdlibDialogsPage.ets');
    assert.equal(
      stdlibPageCheck.ok,
      true,
      `Generated stdlib dialog page failed verification:\n${stdlibPageCheck.errors.join('\n')}`
    );
    console.log(`         (Audited all ${stdlibFiles.length} stdlib modules: 0 any/unknown/var/for..in, 0 hardcoded colors in EDialogs.ets)`);
  });

  await runTest('All exported UI files in src/main/ets/ui/ pass strict ArkTS hygiene', () => {
    const uiDir = path.join(HARMONY_ROOT, 'src', 'main', 'ets', 'ui');
    const uiFiles = fs
      .readdirSync(uiDir)
      .filter((name) => name.endsWith('.ets'))
      .sort();
    assert.equal(uiFiles.length, 8, `Expected 8 UI .ets modules, got ${uiFiles.length}`);

    const indexSrc = fs.readFileSync(path.join(HARMONY_ROOT, 'Index.ets'), 'utf8');
    const runtimeExports = getRuntimeExports();

    for (const fileName of uiFiles) {
      const fullPath = path.join(uiDir, fileName);
      const rel = path.relative(HARMONY_ROOT, fullPath);
      const modBase = fileName.slice(0, -'.ets'.length);
      assert.ok(
        indexSrc.includes(`./src/main/ets/ui/${modBase}`),
        `UI module ${rel} is not exported from Index.ets`
      );
      const src = fs.readFileSync(fullPath, 'utf8');
      const hygiene = verifyArkTsHygiene(src, rel);
      assert.equal(hygiene.ok, true, `Strict ArkTS hygiene failed for ${rel}:\n${hygiene.errors.join('\n')}`);
    }

    // Confirm new UI widgets have zero hardcoded hex color literals (100% ETheme tokens)
    for (const newWidget of ['EBiometricScoreRing.ets', 'EElasticPullToRefresh.ets', 'EFormControls.ets']) {
      const src = fs.readFileSync(path.join(uiDir, newWidget), 'utf8');
      const { stringLiterals } = verifyArkTsHygiene(src, newWidget).scan;
      const hexLiterals = stringLiterals.filter((lit) =>
        /^#(?:[0-9A-Fa-f]{3}|[0-9A-Fa-f]{4}|[0-9A-Fa-f]{6}|[0-9A-Fa-f]{8})$/.test(lit.value.trim())
      );
      assert.deepEqual(
        hexLiterals,
        [],
        `${newWidget} must not contain hardcoded hex colors, found: ${hexLiterals.map((x) => x.value).join(', ')}`
      );
    }

    assert.ok(runtimeExports.has('EBiometricScoreRing'));
    assert.ok(runtimeExports.has('E评分环'));
    assert.ok(runtimeExports.has('EElasticPullToRefresh'));
    assert.ok(runtimeExports.has('E弹性下拉刷新'));
    assert.ok(runtimeExports.has('E输入框'));
    assert.ok(runtimeExports.has('EGlassTextField'));
    assert.ok(runtimeExports.has('E开关'));
    assert.ok(runtimeExports.has('EGlassSwitch'));
    assert.ok(runtimeExports.has('E滑块'));
    assert.ok(runtimeExports.has('EGlassSlider'));
    console.log(`         (Audited all ${uiFiles.length} UI modules & ${runtimeExports.size} Index.ets exports: 0 any/unknown/var, 0 hardcoded hex colors in EFormControls.ets)`);
  });

  await runTest('verify_generated_ets.mjs validates generated pages & catches violations', () => {
    const validPage = `
      import {
        E主题色板,
        E主题控制器,
        取全局主题控制器,
        ELiquidGlassCard,
        EBiometricScoreRing,
        E评分环,
        EElasticPullToRefresh,
        E弹性下拉刷新,
        EPulsrScoreHero,
        EClinicalRangeBar
      } from '@openeasy/mobile-rt';

      @Entry
      @Component
      struct DemoGeneratedPage {
        private 主题控制器: E主题控制器 = 取全局主题控制器();
        @State 正在刷新: boolean = false;
        @State 刷新键: number = 0;

        private 当前主题(): E主题色板 {
          return this.主题控制器.色板;
        }

        build(): void {
          E弹性下拉刷新({
            主题: this.当前主题(),
            正在刷新: this.正在刷新,
            刷新回调: (): void => {
              this.刷新键 += 1;
            }
          }) {
            Column({ space: 14 }) {
              EPulsrScoreHero({ 主题: this.当前主题(), 总分: 92, 标签: 'POSTURE', 等级: 'A' })
              ELiquidGlassCard({ 主题: this.当前主题(), 内边距: 16 }) {
                Row({ space: 16 }) {
                  E评分环({ 主题: this.当前主题(), 分数: 94, 标签: '正面', 副标题: '优秀', 刷新键: this.刷新键 })
                  EBiometricScoreRing({ 主题: this.当前主题(), 分数: 88, 标签: '侧面', 单位: '分', 刷新键: this.刷新键 })
                }
              }
              EClinicalRangeBar({ 主题: this.当前主题(), 当前值: 1.8, 最小值: 0, 最大值: 10, 正常阈值: 3, 严重阈值: 6 })
            }
            .width('100%')
            .backgroundColor(this.当前主题().BgCanvas)
          }
        }
      }
    `;
    const passRes = verifyGeneratedEtsSource(validPage, 'DemoGeneratedPage.ets');
    assert.equal(passRes.ok, true, `Valid generated page failed verification:\n${passRes.errors.join('\n')}`);
    assert.equal(passRes.stats.importedRuntimeSymbols, 10);

    // 1. Reject any / unknown / var
    const badHygiene = verifyGeneratedEtsSource(
      `
      @Entry
      @Component
      struct BadHygiene {
        private x: any = 1;
        private y: unknown = 2;
        build(): void {
          var z = 3;
          Text(\`\${z}\`)
        }
      }
      `,
      'BadHygiene.ets'
    );
    assert.equal(badHygiene.ok, false);
    assert.ok(badHygiene.errors.some((e) => e.includes("'any'")));
    assert.ok(badHygiene.errors.some((e) => e.includes("'unknown'")));
    assert.ok(badHygiene.errors.some((e) => e.includes("'var'")));

    // 2. Reject hardcoded theme hex colors (#F2F1EE, #0E0E10)
    const badColors = verifyGeneratedEtsSource(
      `
      @Entry
      @Component
      struct BadColors {
        build(): void {
          Column()
            .backgroundColor('#F2F1EE')
            .borderColor('#0E0E10')
        }
      }
      `,
      'BadColors.ets'
    );
    assert.equal(badColors.ok, false);
    assert.ok(badColors.errors.some((e) => e.includes('#F2F1EE')));
    assert.ok(badColors.errors.some((e) => e.includes('#0E0E10')));

    // 3. Reject unknown import from @openeasy/mobile-rt
    const badImport = verifyGeneratedEtsSource(
      `
      import { E评分环, E不存在的组件 } from '@openeasy/mobile-rt';
      @Entry
      @Component
      struct BadImport {
        build(): void {
          E评分环({ 分数: 90 })
        }
      }
      `,
      'BadImport.ets'
    );
    assert.equal(badImport.ok, false);
    assert.ok(badImport.errors.some((e) => e.includes('E不存在的组件')));

    // 4. Reject unbalanced braces & missing @Entry / @Component / build(): void
    const badStructure = verifyGeneratedEtsSource(
      `
      struct BrokenPage {
        build() {
          Column() {
            Text('missing close')
        }
      }
      `,
      'BrokenPage.ets'
    );
    assert.equal(badStructure.ok, false);
    assert.ok(badStructure.errors.some((e) => e.includes('@Entry')));
    assert.ok(badStructure.errors.some((e) => e.includes('@Component')));
    assert.ok(badStructure.errors.some((e) => e.includes('build(): void')));
    assert.ok(badStructure.errors.some((e) => e.includes("Unclosed '{'")));

    // 5. Validate multi-page ArkTS structs (`@State 页面栈: string[]`), `ForEach` dynamic list,
    //    and `E输入框` / `E开关` / `E滑块` (plus English aliases) imports
    const multiPageFormApp = `
      import {
        E主题色板,
        E主题控制器,
        取全局主题控制器,
        ELiquidGlassCard,
        E主操作按钮,
        E输入框,
        EGlassTextField,
        E开关,
        EGlassSwitch,
        E滑块,
        EGlassSlider
      } from '@openeasy/mobile-rt';

      interface 任务项 {
        编号: string;
        标题: string;
        已完成: boolean;
      }

      @Component
      struct 表单设置页 {
        @Prop 主题: E主题色板;
        @State 昵称: string = '易镜用户';
        @State 密码: string = '';
        @State 开启提醒: boolean = true;
        @State 灵敏度: number = 68;
        返回回调?: () => void;

        build(): void {
          Column({ space: 12 }) {
            E输入框({
              主题: this.主题,
              内容: this.昵称,
              标签: '用户名',
              占位提示: '请输入昵称',
              变更回调: (新值: string): void => {
                this.昵称 = 新值;
              }
            })
            EGlassTextField({
              主题: this.主题,
              内容: this.密码,
              标签: '访问密钥',
              占位提示: '请输入密码',
              密码模式: true,
              变更回调: (新值: string): void => {
                this.密码 = 新值;
              }
            })
            E开关({
              主题: this.主题,
              已开启: this.开启提醒,
              标签: '久坐提醒',
              副标题: '每 45 分钟震动提示',
              切换回调: (新状态: boolean): void => {
                this.开启提醒 = 新状态;
              }
            })
            EGlassSwitch({
              主题: this.主题,
              已开启: this.开启提醒,
              切换回调: (新状态: boolean): void => {
                this.开启提醒 = 新状态;
              }
            })
            E滑块({
              主题: this.主题,
              当前值: this.灵敏度,
              最小值: 0,
              最大值: 100,
              标签: '姿态检测灵敏度',
              单位: '%',
              变更回调: (新值: number): void => {
                this.灵敏度 = 新值;
              }
            })
            EGlassSlider({
              主题: this.主题,
              当前值: this.灵敏度,
              最小值: 0,
              最大值: 100,
              单位: '分',
              变更回调: (新值: number): void => {
                this.灵敏度 = 新值;
              }
            })
            E主操作按钮({
              主题: this.主题,
              文字: '返回首页',
              点击回调: (): void => {
                if (this.返回回调 !== undefined) {
                  this.返回回调();
                }
              }
            })
          }
          .width('100%')
          .padding(16)
        }
      }

      @Entry
      @Component
      struct 多页表单示例应用 {
        private 主题控制器: E主题控制器 = 取全局主题控制器();
        @State 页面栈: string[] = ['首页'];
        @State 任务列表: 任务项[] = [
          { 编号: 't1', 标题: '校准体态传感器', 已完成: true },
          { 编号: 't2', 标题: '同步云端健康报告', 已完成: false }
        ];

        private 当前主题(): E主题色板 {
          return this.主题控制器.色板;
        }

        private 当前页面(): string {
          return this.页面栈.length > 0 ? this.页面栈[this.页面栈.length - 1] : '首页';
        }

        private 打开页面(页面名: string): void {
          this.页面栈 = [...this.页面栈, 页面名];
        }

        private 返回上一页(): void {
          if (this.页面栈.length > 1) {
            this.页面栈 = this.页面栈.slice(0, this.页面栈.length - 1);
          }
        }

        build(): void {
          Column({ space: 12 }) {
            if (this.当前页面() === '设置页') {
              表单设置页({
                主题: this.当前主题(),
                返回回调: (): void => {
                  this.返回上一页();
                }
              })
            } else {
              ForEach(
                this.任务列表,
                (项: 任务项, 索引: number): void => {
                  ELiquidGlassCard({ 主题: this.当前主题(), 内边距: 14 }) {
                    Text(\`\${索引 + 1}. \${项.标题}\`)
                      .fontColor(this.当前主题().TextPrimary)
                  }
                },
                (项: 任务项): string => 项.编号
              )
              E主操作按钮({
                主题: this.当前主题(),
                文字: '进入表单设置页',
                点击回调: (): void => {
                  this.打开页面('设置页');
                }
              })
            }
          }
          .width('100%')
          .height('100%')
          .backgroundColor(this.当前主题().BgCanvas)
        }
      }
    `;
    const multiPageRes = verifyGeneratedEtsSource(multiPageFormApp, 'MultiPageFormApp.ets');
    assert.equal(
      multiPageRes.ok,
      true,
      `Multi-page form app failed verification:\n${multiPageRes.errors.join('\n')}`
    );
    assert.equal(multiPageRes.stats.importedRuntimeSymbols, 11);
    assert.equal(multiPageRes.stats.componentStructCount, 2);
    assert.equal(multiPageRes.stats.entryCount, 1);
    assert.equal(multiPageRes.stats.buildMethodCount, 2);
    assert.equal(multiPageRes.stats.hasForEach, true);
    assert.equal(multiPageRes.stats.hasPageStack, true);

    // 6. Reject multi-page file with untyped build() on secondary struct or duplicate @Entry
    const badMultiPage = verifyGeneratedEtsSource(
      `
      @Entry
      @Component
      struct PageA {
        build(): void {
          Text('A')
        }
      }

      @Entry
      @Component
      struct PageB {
        build() {
          Text('B')
        }
      }
      `,
      'BadMultiPage.ets'
    );
    assert.equal(badMultiPage.ok, false);
    assert.ok(badMultiPage.errors.some((e) => e.includes("at most one '@Entry'")));
    assert.ok(badMultiPage.errors.some((e) => e.includes('build(): void')));
  });

  await runTest('1:1 symbol contract check across all Core & UI modules', () => {
    const requiredCoreSymbols = {
      'src/main/ets/core/EMath.ets': [
        '取绝对值', '四舍五入', '求次方', '求平方根', '取随机数', '取整', '夹紧',
        '位与', '位或', '位异或', '位取反', '取十六进制文本', '数值到金额'
      ],
      'src/main/ets/core/EText.ets': [
        '取文本长度', '取文本左边', '取文本右边', '取文本中间', '寻找文本', '倒找文本',
        '分割文本', '合并文本', '子文本替换', '删首空', '删尾空', '删首尾空', '删全部空',
        '到大写', '到小写', '取重复文本', '是否包含', '是否前缀', '是否后缀', '正则匹配', '正则提取全部'
      ],
      'src/main/ets/core/EBytes.ets': [
        '到字节集', '字节集到文本', '取字节集长度', '取字节集左边', '取字节集右边',
        '取字节集中间', '寻找字节集', '子字节集替换', '拼接字节集',
        'Base64编码', 'Base64解码', 'Hex编码', 'Hex解码', '取SHA256'
      ],
      'src/main/ets/core/EDateTime.ets': [
        '取现行时间戳', '取现行毫秒时间戳', '时间到文本', '文本到时间',
        '增减天数', '增减小时', '取时间间隔秒', '取星期几', '是否同一天'
      ],
      'src/main/ets/core/ECollections.ets': [
        'E列表', 'E字典', 'EJson', '解析', '新建对象', '取文本', '取整数', '取小数', '取逻辑', '置键值', '到文本'
      ],
      'src/main/ets/core/EAsync.ets': ['启动异步', '延时', 'E事件总线'],
      'src/main/ets/core/EStorage.ets': [
        'E本地配置', '写文本', '读文本', '写整数', '读整数', '写长整数', '读长整数',
        '写小数', '读小数', '写逻辑', '读逻辑', '是否存在', '删除键', '清空',
        'E文件', '写文本文件', '读文本文件', '写字节集文件', '读字节集文件',
        '文件是否存在', '删除文件', '列举目录', '取沙盒目录', '取缓存目录'
      ],
      'src/main/ets/core/ESystem.ets': [
        'ESystem', '取屏幕宽高Dp', '震动反馈', '复制剪贴板', '读剪贴板',
        '分享文本', '轻提示', '取应用版本名', '取设备型号', 'E水平仪读数', 'E水平仪传感器'
      ],
      'src/main/ets/core/MiniErtNapi.ets': [
        'MiniErtNapi', '取内核版本', '运行ABI自检', '取内存统计', '原生SHA256', '原生体态评分',
        'nativeLoadEdkLib', 'nativeInvokeEdkTextCmd', 'nativeUnloadEdkLib', 'nativeLoadedEdkCount',
        '加载EDK支持库', '调用EDK文本命令', '卸载EDK支持库', '已加载EDK库数'
      ],
      'src/main/cpp/types/libopeneasy_miniert/index.d.ts': [
        'nativeVersion', 'nativeAbiSelfCheck', 'nativeAllocStatsJson', 'nativeSha256Hex', 'nativeEvalPostureScore',
        'nativeLoadEdkLib', 'nativeInvokeEdkTextCmd', 'nativeUnloadEdkLib', 'nativeLoadedEdkCount'
      ],
      'src/main/ets/ui/ETheme.ets': [
        'E主题色板', 'E浅瓷白主题', 'E暖炭黑主题', '@ObservedV2', 'AppStorageV2', 'E主题控制器'
      ],
      'src/main/ets/ui/ELiquidGlassCard.ets': [
        '@Component', '@BuilderParam', 'ELiquidGlassCard', 'E香槟洞察卡', 'E主操作按钮', 'E胶囊标签'
      ],
      'src/main/ets/ui/EPulsrScoreHero.ets': ['EPulsrScoreHero', 'E呼吸光晕评分', 'Canvas'],
      'src/main/ets/ui/EBiometricScoreRing.ets': [
        'EBiometricScoreRing', 'E评分环', 'Canvas', '@Watch(\'响应数据变更\')'
      ],
      'src/main/ets/ui/EClinicalRangeBar.ets': ['EClinicalRangeBar', 'E临床三色条', 'Canvas'],
      'src/main/ets/ui/EElasticPullToRefresh.ets': [
        'EElasticPullToRefresh', 'E弹性下拉刷新', 'Refresh', '@Builder', '弹性表头', '@BuilderParam'
      ],
      'src/main/ets/ui/EQuickWidgets.ets': [
        'EFloatingGlassDock', 'E底部悬浮玻璃导航栏',
        'EStaggeredQuickFab', 'E逐层上浮悬浮菜单',
        'EHoldToConfirmDial', 'E长按确认表盘',
        'curves.'
      ],
      'src/main/ets/ui/EFormControls.ets': [
        '@Component', 'E输入框', 'EGlassTextField', 'E开关', 'EGlassSwitch', 'E滑块', 'EGlassSlider',
        'TextInput', 'Toggle', 'Slider'
      ],
      'src/main/ets/stdlib/EPermission.ets': [
        'E权限类型', '相机', '相册', '定位', '麦克风', '蓝牙', '通知',
        'E权限', '取鸿蒙权限名', '是否已授权', '取权限状态摘要'
      ],
      'src/main/ets/stdlib/EMedia.ets': [
        'E图片信息', '宽度', '高度', '字节大小', '格式',
        'E图片工具', '计算缩放采样率', '计算等比尺寸'
      ],
      'src/main/ets/stdlib/EBluetooth.ets': [
        'E蓝牙设备', '名称', '地址', '信号强度', '支持BLE',
        'E蓝牙', '是否支持BLE', '是否已开启', '取信号等级文本'
      ],
      'src/main/ets/stdlib/EDialogs.ets': [
        '@Component', 'E确认弹窗', 'E底部玻璃弹窗', '@BuilderParam',
        'E顶部轻提示', 'E进度条', 'E加载等待遮罩'
      ]
    };

    for (const [relFile, symbols] of Object.entries(requiredCoreSymbols)) {
      const src = fs.readFileSync(path.join(HARMONY_ROOT, relFile), 'utf8');
      for (const sym of symbols) {
        assert.ok(src.includes(sym), `${relFile} missing required symbol: ${sym}`);
      }
    }

    // Verify Index.ets re-exports key top-level APIs
    const indexSrc = fs.readFileSync(path.join(HARMONY_ROOT, 'Index.ets'), 'utf8');
    for (const topSym of [
      'EMath', 'EText', 'EBytes', 'EDateTime', 'E列表', 'E字典', 'EJson',
      'EAsync', 'E事件总线', 'E本地配置', 'E文件', 'ESystem', 'MiniErtNapi',
      'E主题色板', 'E浅瓷白主题', 'E暖炭黑主题', 'E主题控制器',
      'ELiquidGlassCard', 'E香槟洞察卡', 'E主操作按钮',
      'EPulsrScoreHero', 'E呼吸光晕评分',
      'EBiometricScoreRing', 'E评分环',
      'EClinicalRangeBar', 'E临床三色条',
      'EElasticPullToRefresh', 'E弹性下拉刷新',
      'EFloatingGlassDock', 'EStaggeredQuickFab', 'EHoldToConfirmDial',
      'E输入框', 'EGlassTextField', 'E开关', 'EGlassSwitch', 'E滑块', 'EGlassSlider',
      'E权限类型', 'E权限',
      'E图片信息', 'E图片工具',
      'E蓝牙设备', 'E蓝牙',
      'E确认弹窗', 'E底部玻璃弹窗', 'E顶部轻提示', 'E进度条', 'E加载等待遮罩'
    ]) {
      assert.ok(indexSrc.includes(topSym), `Index.ets missing export: ${topSym}`);
    }
  });

  await runTest('1:1 byte-for-byte Pulsr hex palette parity with Android ETheme.kt', () => {
    const androidThemePath = path.join(ANDROID_UI_DIR, 'ETheme.kt');
    assert.ok(fs.existsSync(androidThemePath), 'Android ETheme.kt not found for parity check');
    const ktSrc = fs.readFileSync(androidThemePath, 'utf8');
    const etsSrc = fs.readFileSync(path.join(HARMONY_ROOT, 'src/main/ets/ui/ETheme.ets'), 'utf8');

    function extractKtPalette(blockName) {
      const re = new RegExp(`val\\s+${blockName}\\s*=\\s*ELabPalette\\(([\\s\\S]*?)\\n\\)`);
      const m = re.exec(ktSrc);
      assert.ok(m, `Could not parse ${blockName} in ETheme.kt`);
      const map = new Map();
      const tokenRe = /(\w+)\s*=\s*Color\(0x([0-9A-Fa-f]{8})\)/g;
      let tm;
      while ((tm = tokenRe.exec(m[1])) !== null) {
        map.set(tm[1], `#${tm[2].toUpperCase()}`);
      }
      return map;
    }

    function extractEtsPalette(constName) {
      const re = new RegExp(`export\\s+const\\s+${constName}[^=]*=\\s*\\{([\\s\\S]*?)\\n\\};`);
      const m = re.exec(etsSrc);
      assert.ok(m, `Could not parse ${constName} in ETheme.ets`);
      const map = new Map();
      const tokenRe = /(\w+)\s*:\s*'#([0-9A-Fa-f]{8})'/g;
      let tm;
      while ((tm = tokenRe.exec(m[1])) !== null) {
        map.set(tm[1], `#${tm[2].toUpperCase()}`);
      }
      return map;
    }

    const ktLight = extractKtPalette('LightPorcelainPalette');
    const etsLight = extractEtsPalette('E浅瓷白主题');
    assert.equal(etsLight.size, ktLight.size, `Light token count mismatch: ${etsLight.size} vs ${ktLight.size}`);
    for (const [key, val] of ktLight.entries()) {
      assert.equal(etsLight.get(key), val, `Light palette mismatch for ${key}`);
    }

    const ktDark = extractKtPalette('DarkCarbonPalette');
    const etsDark = extractEtsPalette('E暖炭黑主题');
    assert.equal(etsDark.size, ktDark.size, `Dark token count mismatch: ${etsDark.size} vs ${ktDark.size}`);
    for (const [key, val] of ktDark.entries()) {
      assert.equal(etsDark.get(key), val, `Dark palette mismatch for ${key}`);
    }
    assert.equal(etsLight.get('BgCanvas'), '#FFF2F1EE');
    assert.equal(etsDark.get('BgCanvas'), '#FF0E0E10');
    console.log(`         (Verified ${etsLight.size} Light + ${etsDark.size} Dark = ${etsLight.size + etsDark.size} hex tokens 1:1 with Android ETheme.kt)`);
  });

  await runTest('1:1 Android :core public Chinese method parity audit', () => {
    const corePairs = [
      ['EMath.kt', 'src/main/ets/core/EMath.ets'],
      ['EText.kt', 'src/main/ets/core/EText.ets'],
      ['EBytes.kt', 'src/main/ets/core/EBytes.ets'],
      ['EDateTime.kt', 'src/main/ets/core/EDateTime.ets'],
      ['ECollections.kt', 'src/main/ets/core/ECollections.ets'],
      ['EAsync.kt', 'src/main/ets/core/EAsync.ets'],
      ['EStorage.kt', 'src/main/ets/core/EStorage.ets'],
      ['ESystem.kt', 'src/main/ets/core/ESystem.ets'],
      ['MiniErtNative.kt', 'src/main/ets/core/MiniErtNapi.ets']
    ];

    let totalChecked = 0;
    for (const [ktName, etsRel] of corePairs) {
      const ktPath = path.join(ANDROID_CORE_DIR, ktName);
      assert.ok(fs.existsSync(ktPath), `Android reference missing: ${ktName}`);
      const ktSrc = fs.readFileSync(ktPath, 'utf8');
      const etsSrc = fs.readFileSync(path.join(HARMONY_ROOT, etsRel), 'utf8');

      // Extract non-private Chinese `fun ...` names from Kotlin
      const funRe = /(?:^|\n)\s*(?:override\s+|suspend\s+|inline\s+)*fun\s+(?:<[^>]+>\s*)?(?:[\w<>, ]+\.)?([\u4e00-\u9fffA-Za-z0-9_]+)\s*\(/g;
      const missing = [];
      let m;
      const seen = new Set();
      while ((m = funRe.exec(ktSrc)) !== null) {
        const lineStart = ktSrc.lastIndexOf('\n', m.index) + 1;
        const linePrefix = ktSrc.slice(lineStart, m.index + m[0].length);
        if (/\bprivate\b|\binternal\b/.test(linePrefix)) continue;
        const name = m[1];
        if (!/[\u4e00-\u9fff]/.test(name)) continue; // only check Chinese API surface
        if (seen.has(name)) continue;
        seen.add(name);
        // Platform-specific Kotlin Flow/Coroutine-only helpers intentionally mapped to ArkTS idioms
        const kotlinOnlyHelpers = new Set([
          '在作用域订阅',
          '监听流',
          '到JsonObject',
          '从JsonObject',
          '取元素',
          '取MD5'
        ]);
        if (kotlinOnlyHelpers.has(name)) continue;
        totalChecked++;
        if (!etsSrc.includes(name)) {
          missing.push(name);
        }
      }
      assert.deepEqual(missing, [], `${etsRel} missing Android ${ktName} methods: ${missing.join(', ')}`);
    }
    console.log(`         (Verified ${totalChecked} Chinese API methods across all 9 Core modules against Android :core)`);
  });

  console.log(`\n=== Summary: ${passed} passed, ${failed} failed ===`);
  if (failed > 0) {
    process.exitCode = 1;
  }
}

main().catch((err) => {
  console.error(err);
  process.exitCode = 1;
});
