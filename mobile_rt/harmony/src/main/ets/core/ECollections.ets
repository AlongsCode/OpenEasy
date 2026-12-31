/**
 * OpenEasy HarmonyOS Core Runtime — 集合与 JSON 模块 (ECollections)
 *
 * 1:1 API-isomorphic to Android `:core` `E列表<T>`, `E字典<K, V>`, `EJson`.
 * Strict ArkTS (API 12+): zero `any` / `unknown`, self-contained RFC 8259 JSON parser & serializer.
 */

/** 易列表：可变有序列表（0-based 索引，1:1 对齐 Android `E列表<T>`） */
export class E列表<T> {
  private 内部列表: T[] = [];

  constructor(初始成员?: T[]) {
    if (初始成员 !== undefined) {
      for (let i: number = 0; i < 初始成员.length; i++) {
        this.内部列表.push(初始成员[i]);
      }
    }
  }

  /** 从可变参数快速创建 E列表 */
  static 从元素创建<T>(...元素: T[]): E列表<T> {
    return new E列表<T>(元素);
  }

  /** 在末尾追加一个成员（支持链式调用） */
  加入成员(元素: T): E列表<T> {
    this.内部列表.push(元素);
    return this;
  }

  /** 批量追加多个成员 */
  加入全部(元素集合: T[]): E列表<T> {
    for (let i: number = 0; i < 元素集合.length; i++) {
      this.内部列表.push(元素集合[i]);
    }
    return this;
  }

  /** 在 0-based 索引处插入成员；越界返回 false */
  插入成员(索引: number, 元素: T): boolean {
    const 位置: number = Math.trunc(索引);
    if (位置 < 0 || 位置 > this.内部列表.length) {
      return false;
    }
    this.内部列表.splice(位置, 0, 元素);
    return true;
  }

  /** 删除 0-based 索引处的成员并返回被删元素；越界返回 undefined */
  删除成员(索引: number): T | undefined {
    const 位置: number = Math.trunc(索引);
    if (位置 < 0 || 位置 >= this.内部列表.length) {
      return undefined;
    }
    const 已删除: T[] = this.内部列表.splice(位置, 1);
    return 已删除.length > 0 ? 已删除[0] : undefined;
  }

  /** 返回成员总数 */
  取成员数(): number {
    return this.内部列表.length;
  }

  /** 返回 0-based 索引处的成员；越界返回 undefined */
  取成员(索引: number): T | undefined {
    const 位置: number = Math.trunc(索引);
    if (位置 < 0 || 位置 >= this.内部列表.length) {
      return undefined;
    }
    return this.内部列表[位置];
  }

  /** 修改 0-based 索引处的成员 */
  置成员(索引: number, 元素: T): boolean {
    const 位置: number = Math.trunc(索引);
    if (位置 < 0 || 位置 >= this.内部列表.length) {
      return false;
    }
    this.内部列表[位置] = 元素;
    return true;
  }

  /** 清空全部成员 */
  清空(): void {
    this.内部列表 = [];
  }

  /** 判断是否为空 */
  是否为空(): boolean {
    return this.内部列表.length === 0;
  }

  /** 判断是否包含指定元素 */
  是否包含(元素: T): boolean {
    return this.内部列表.indexOf(元素) !== -1;
  }

  /** 就地去重（保持首次出现顺序），返回自身 */
  去重(): E列表<T> {
    const 已见: Set<T> = new Set<T>();
    const 新列表: T[] = [];
    for (let i: number = 0; i < this.内部列表.length; i++) {
      const 项: T = this.内部列表[i];
      if (!已见.has(项)) {
        已见.add(项);
        新列表.push(项);
      }
    }
    this.内部列表 = 新列表;
    return this;
  }

  /** 就地排序（支持自定义比较器），返回自身 */
  排序(比较器?: (a: T, b: T) => number): E列表<T> {
    if (比较器 !== undefined) {
      this.内部列表.sort(比较器);
    } else {
      this.内部列表.sort();
    }
    return this;
  }

  /** 遍历列表 */
  遍历(回调: (元素: T, 索引: number) => void): void {
    for (let i: number = 0; i < this.内部列表.length; i++) {
      回调(this.内部列表[i], i);
    }
  }

  /** 过滤并返回新列表 */
  过滤(条件: (元素: T, 索引: number) => boolean): E列表<T> {
    const 结果: E列表<T> = new E列表<T>();
    for (let i: number = 0; i < this.内部列表.length; i++) {
      if (条件(this.内部列表[i], i)) {
        结果.加入成员(this.内部列表[i]);
      }
    }
    return 结果;
  }

  /** 映射并返回新列表 */
  映射<R>(转换: (元素: T, 索引: number) => R): E列表<R> {
    const 结果: E列表<R> = new E列表<R>();
    for (let i: number = 0; i < this.内部列表.length; i++) {
      结果.加入成员(转换(this.内部列表[i], i));
    }
    return 结果;
  }

  /** 导出只读数组快照 */
  转只读列表(): T[] {
    return this.内部列表.slice(0);
  }
}

/** 易字典：保持插入顺序的可变键值字典（1:1 对齐 Android `E字典<K, V>`） */
export class E字典<K, V> {
  private readonly 内部映射: Map<K, V> = new Map<K, V>();

  constructor(初始映射?: Map<K, V>) {
    if (初始映射 !== undefined) {
      初始映射.forEach((值: V, 键: K) => {
        this.内部映射.set(键, 值);
      });
    }
  }

  /** 写入或覆盖键值对，返回自身以支持链式调用 */
  置键值(键: K, 值: V): E字典<K, V> {
    this.内部映射.set(键, 值);
    return this;
  }

  /** 获取指定键对应的值；键不存在时返回默认值（若提供）或 undefined */
  取键值(键: K, 默认值?: V): V | undefined {
    if (this.内部映射.has(键)) {
      const 命中: V | undefined = this.内部映射.get(键);
      if (命中 !== undefined) {
        return 命中;
      }
    }
    return 默认值;
  }

  /** 获取指定键对应的值；键不存在时保证返回非空默认值 */
  取键值或默认(键: K, 默认值: V): V {
    if (this.内部映射.has(键)) {
      const 命中: V | undefined = this.内部映射.get(键);
      if (命中 !== undefined) {
        return 命中;
      }
    }
    return 默认值;
  }

  /** 删除指定键并返回其原值；键不存在返回 undefined */
  删除键(键: K): V | undefined {
    if (!this.内部映射.has(键)) {
      return undefined;
    }
    const 原值: V | undefined = this.内部映射.get(键);
    this.内部映射.delete(键);
    return 原值;
  }

  /** 判断指定键是否存在 */
  是否存在(键: K): boolean {
    return this.内部映射.has(键);
  }

  /** 返回键值对总数 */
  取成员数(): number {
    return this.内部映射.size;
  }

  /** 返回全部键的有序数组 */
  取全部键(): K[] {
    const 键列表: K[] = [];
    this.内部映射.forEach((_值: V, 键: K) => {
      键列表.push(键);
    });
    return 键列表;
  }

  /** 返回全部值的有序数组 */
  取全部值(): V[] {
    const 值列表: V[] = [];
    this.内部映射.forEach((值: V) => {
      值列表.push(值);
    });
    return 值列表;
  }

  /** 清空全部键值对 */
  清空(): void {
    this.内部映射.clear();
  }

  /** 导出只读 Map 副本 */
  转只读映射(): Map<K, V> {
    const 副本: Map<K, V> = new Map<K, V>();
    this.内部映射.forEach((值: V, 键: K) => {
      副本.set(键, 值);
    });
    return 副本;
  }
}

/** 严格类型 JSON 值联合定义（零 any / 零 unknown） */
export type EJson值 = string | number | boolean | null | EJson | EJson值[];

/** RFC 8259 纯 ArkTS JSON 解析器 */
class EJson解析器 {
  private readonly 源: string;
  private 位置: number = 0;

  constructor(源文本: string) {
    this.源 = 源文本;
  }

  解析根对象(): EJson {
    this.跳过空白();
    if (this.位置 >= this.源.length) {
      throw new Error('EJson.解析失败: 输入为空');
    }
    const 根值: EJson值 = this.解析值();
    this.跳过空白();
    if (this.位置 < this.源.length) {
      throw new Error(`EJson.解析失败: 位置 ${this.位置} 存在多余字符`);
    }
    if (根值 instanceof EJson) {
      return 根值;
    }
    throw new Error('JSON 根节点必须是对象类型');
  }

  private 跳过空白(): void {
    while (this.位置 < this.源.length) {
      const 码: number = this.源.charCodeAt(this.位置);
      if (码 === 32 || 码 === 9 || 码 === 10 || 码 === 13) {
        this.位置++;
      } else {
        break;
      }
    }
  }

  private 解析值(): EJson值 {
    this.跳过空白();
    if (this.位置 >= this.源.length) {
      throw new Error('EJson.解析失败: 意外结束');
    }
    const 字符: string = this.源.charAt(this.位置);
    if (字符 === '{') {
      return this.解析对象();
    }
    if (字符 === '[') {
      return this.解析数组();
    }
    if (字符 === '"') {
      return this.解析字符串();
    }
    if (字符 === 't') {
      return this.解析字面量('true', true);
    }
    if (字符 === 'f') {
      return this.解析字面量('false', false);
    }
    if (字符 === 'n') {
      return this.解析字面量('null', null);
    }
    if (字符 === '-' || (字符 >= '0' && 字符 <= '9')) {
      return this.解析数字();
    }
    throw new Error(`EJson.解析失败: 位置 ${this.位置} 遇到非法字符 '${字符}'`);
  }

  private 解析字面量<T extends boolean | null>(期望: string, 返回值: T): T {
    if (this.源.slice(this.位置, this.位置 + 期望.length) !== 期望) {
      throw new Error(`EJson.解析失败: 位置 ${this.位置} 期望 '${期望}'`);
    }
    this.位置 += 期望.length;
    return 返回值;
  }

  private 解析对象(): EJson {
    this.位置++;
    const 对象: EJson = EJson.新建对象();
    this.跳过空白();
    if (this.位置 < this.源.length && this.源.charAt(this.位置) === '}') {
      this.位置++;
      return 对象;
    }

    while (this.位置 < this.源.length) {
      this.跳过空白();
      if (this.源.charAt(this.位置) !== '"') {
        throw new Error(`EJson.解析失败: 位置 ${this.位置} 期望对象键名字符串`);
      }
      const 键: string = this.解析字符串();
      this.跳过空白();
      if (this.位置 >= this.源.length || this.源.charAt(this.位置) !== ':') {
        throw new Error(`EJson.解析失败: 位置 ${this.位置} 期望 ':'`);
      }
      this.位置++;
      const 值: EJson值 = this.解析值();
      对象.置键值(键, 值);
      this.跳过空白();
      if (this.位置 >= this.源.length) {
        throw new Error('EJson.解析失败: 对象未闭合');
      }
      const 分隔符: string = this.源.charAt(this.位置);
      if (分隔符 === '}') {
        this.位置++;
        return 对象;
      }
      if (分隔符 === ',') {
        this.位置++;
        continue;
      }
      throw new Error(`EJson.解析失败: 位置 ${this.位置} 期望 ',' 或 '}'`);
    }
    throw new Error('EJson.解析失败: 对象未闭合');
  }

  private 解析数组(): EJson值[] {
    this.位置++;
    const 数组: EJson值[] = [];
    this.跳过空白();
    if (this.位置 < this.源.length && this.源.charAt(this.位置) === ']') {
      this.位置++;
      return 数组;
    }

    while (this.位置 < this.源.length) {
      数组.push(this.解析值());
      this.跳过空白();
      if (this.位置 >= this.源.length) {
        throw new Error('EJson.解析失败: 数组未闭合');
      }
      const 分隔符: string = this.源.charAt(this.位置);
      if (分隔符 === ']') {
        this.位置++;
        return 数组;
      }
      if (分隔符 === ',') {
        this.位置++;
        continue;
      }
      throw new Error(`EJson.解析失败: 位置 ${this.位置} 期望 ',' 或 ']'`);
    }
    throw new Error('EJson.解析失败: 数组未闭合');
  }

  private 解析字符串(): string {
    this.位置++;
    const 字符列表: string[] = [];
    while (this.位置 < this.源.length) {
      const 字符: string = this.源.charAt(this.位置);
      this.位置++;
      if (字符 === '"') {
        return 字符列表.join('');
      }
      if (字符 === '\\') {
        if (this.位置 >= this.源.length) {
          throw new Error('EJson.解析失败: 转义序列未结束');
        }
        const 转义: string = this.源.charAt(this.位置);
        this.位置++;
        if (转义 === '"') {
          字符列表.push('"');
        } else if (转义 === '\\') {
          字符列表.push('\\');
        } else if (转义 === '/') {
          字符列表.push('/');
        } else if (转义 === 'b') {
          字符列表.push('\b');
        } else if (转义 === 'f') {
          字符列表.push('\f');
        } else if (转义 === 'n') {
          字符列表.push('\n');
        } else if (转义 === 'r') {
          字符列表.push('\r');
        } else if (转义 === 't') {
          字符列表.push('\t');
        } else if (转义 === 'u') {
          const 十六进制: string = this.源.slice(this.位置, this.位置 + 4);
          if (!/^[0-9a-fA-F]{4}$/.test(十六进制)) {
            throw new Error(`EJson.解析失败: 非法 Unicode 转义 \\u${十六进制}`);
          }
          this.位置 += 4;
          字符列表.push(String.fromCharCode(parseInt(十六进制, 16)));
        } else {
          throw new Error(`EJson.解析失败: 不支持的转义字符 \\${转义}`);
        }
      } else {
        字符列表.push(字符);
      }
    }
    throw new Error('EJson.解析失败: 字符串未闭合');
  }

  private 解析数字(): number {
    const 起点: number = this.位置;
    if (this.源.charAt(this.位置) === '-') {
      this.位置++;
    }
    while (this.位置 < this.源.length && this.是数字字符(this.源.charAt(this.位置))) {
      this.位置++;
    }
    if (this.位置 < this.源.length && this.源.charAt(this.位置) === '.') {
      this.位置++;
      while (this.位置 < this.源.length && this.是数字字符(this.源.charAt(this.位置))) {
        this.位置++;
      }
    }
    if (
      this.位置 < this.源.length &&
      (this.源.charAt(this.位置) === 'e' || this.源.charAt(this.位置) === 'E')
    ) {
      this.位置++;
      if (
        this.位置 < this.源.length &&
        (this.源.charAt(this.位置) === '+' || this.源.charAt(this.位置) === '-')
      ) {
        this.位置++;
      }
      while (this.位置 < this.源.length && this.是数字字符(this.源.charAt(this.位置))) {
        this.位置++;
      }
    }

    const 切片: string = this.源.slice(起点, this.位置);
    const 数值: number = Number(切片);
    if (Number.isNaN(数值) || 切片.length === 0) {
      throw new Error(`EJson.解析失败: 非法数字 '${切片}'`);
    }
    return 数值;
  }

  private 是数字字符(字符: string): boolean {
    return 字符 >= '0' && 字符 <= '9';
  }
}

function 转义Json字符串(文本: string): string {
  const 输出: string[] = ['"'];
  for (let i: number = 0; i < 文本.length; i++) {
    const 码: number = 文本.charCodeAt(i);
    if (码 === 34) {
      输出.push('\\"');
    } else if (码 === 92) {
      输出.push('\\\\');
    } else if (码 === 8) {
      输出.push('\\b');
    } else if (码 === 12) {
      输出.push('\\f');
    } else if (码 === 10) {
      输出.push('\\n');
    } else if (码 === 13) {
      输出.push('\\r');
    } else if (码 === 9) {
      输出.push('\\t');
    } else if (码 < 32) {
      const hex: string = 码.toString(16);
      输出.push('\\u' + '0'.repeat(4 - hex.length) + hex);
    } else {
      输出.push(文本.charAt(i));
    }
  }
  输出.push('"');
  return 输出.join('');
}

function 序列化Json值(值: EJson值, 缩进宽度: number, 层级: number): string {
  if (值 === null) {
    return 'null';
  }
  if (typeof 值 === 'string') {
    return 转义Json字符串(值);
  }
  if (typeof 值 === 'number') {
    return Number.isFinite(值) ? 值.toString() : '0';
  }
  if (typeof 值 === 'boolean') {
    return 值 ? 'true' : 'false';
  }
  if (值 instanceof EJson) {
    return 值.内部序列化(缩进宽度, 层级);
  }
  if (Array.isArray(值)) {
    if (值.length === 0) {
      return '[]';
    }
    const 子缩进: string = 缩进宽度 > 0 ? '\n' + ' '.repeat(缩进宽度 * (层级 + 1)) : '';
    const 尾缩进: string = 缩进宽度 > 0 ? '\n' + ' '.repeat(缩进宽度 * 层级) : '';
    const 分隔符: string = 缩进宽度 > 0 ? ',' + 子缩进 : ',';
    const 元素文本: string[] = [];
    for (let i: number = 0; i < 值.length; i++) {
      元素文本.push(序列化Json值(值[i], 缩进宽度, 层级 + 1));
    }
    return '[' + 子缩进 + 元素文本.join(分隔符) + 尾缩进 + ']';
  }
  return 'null';
}

/** 易 JSON 对象（1:1 对齐 Android `:core` `EJson`） */
export class EJson {
  private readonly 字段表: Map<string, EJson值> = new Map<string, EJson值>();

  /** 解析 JSON 对象文本为 EJson */
  static 解析(json文本: string): EJson {
    const 解析器: EJson解析器 = new EJson解析器(json文本);
    return 解析器.解析根对象();
  }

  /** 新建一个空的 EJson 对象 */
  static 新建对象(): EJson {
    return new EJson();
  }

  /** 读取文本字段 */
  取文本(键: string, 默认值: string = ''): string {
    const 值: EJson值 | undefined = this.字段表.get(键);
    if (值 === undefined || 值 === null) {
      return 默认值;
    }
    if (typeof 值 === 'string') {
      return 值;
    }
    if (typeof 值 === 'number' || typeof 值 === 'boolean') {
      return 值.toString();
    }
    return 序列化Json值(值, 0, 0);
  }

  /** 读取整数字段 */
  取整数(键: string, 默认值: number = 0): number {
    const 值: EJson值 | undefined = this.字段表.get(键);
    if (typeof 值 === 'number' && Number.isFinite(值)) {
      return Math.trunc(值);
    }
    if (typeof 值 === 'string') {
      const 解析值: number = parseFloat(值);
      return Number.isNaN(解析值) ? 默认值 : Math.trunc(解析值);
    }
    return 默认值;
  }

  /** 读取长整数字段 */
  取长整数(键: string, 默认值: number = 0): number {
    return this.取整数(键, 默认值);
  }

  /** 读取双精度小数字段 */
  取小数(键: string, 默认值: number = 0): number {
    const 值: EJson值 | undefined = this.字段表.get(键);
    if (typeof 值 === 'number' && Number.isFinite(值)) {
      return 值;
    }
    if (typeof 值 === 'string') {
      const 解析值: number = parseFloat(值);
      return Number.isNaN(解析值) ? 默认值 : 解析值;
    }
    return 默认值;
  }

  /** 读取逻辑型（布尔）字段 */
  取逻辑(键: string, 默认值: boolean = false): boolean {
    const 值: EJson值 | undefined = this.字段表.get(键);
    if (typeof 值 === 'boolean') {
      return 值;
    }
    if (typeof 值 === 'number') {
      return 值 !== 0;
    }
    if (typeof 值 === 'string') {
      const 小写: string = 值.trim().toLowerCase();
      if (小写 === 'true' || 小写 === '1') {
        return true;
      }
      if (小写 === 'false' || 小写 === '0') {
        return false;
      }
    }
    return 默认值;
  }

  /** 读取嵌套子 EJson 对象 */
  取对象(键: string): EJson | undefined {
    const 值: EJson值 | undefined = this.字段表.get(键);
    return 值 instanceof EJson ? 值 : undefined;
  }

  /** 读取数组字段 */
  取数组(键: string): EJson值[] {
    const 值: EJson值 | undefined = this.字段表.get(键);
    return Array.isArray(值) ? 值.slice(0) : [];
  }

  /** 判断键是否存在 */
  是否存在(键: string): boolean {
    return this.字段表.has(键);
  }

  /** 删除键 */
  删除键(键: string): boolean {
    return this.字段表.delete(键);
  }

  /** 返回全部顶层键名 */
  取全部键(): string[] {
    const 列表: string[] = [];
    this.字段表.forEach((_值: EJson值, 键: string) => {
      列表.push(键);
    });
    return 列表;
  }

  /** 写入键值（支持链式调用；非有限数值自动降级为 0 以保证合法 JSON） */
  置键值(键: string, 值: EJson值): EJson {
    if (typeof 值 === 'number' && !Number.isFinite(值)) {
      this.字段表.set(键, 0);
    } else {
      this.字段表.set(键, 值);
    }
    return this;
  }

  /** 序列化为紧凑单行 JSON 文本 */
  到文本(): string {
    return this.内部序列化(0, 0);
  }

  /** 序列化为带缩进的美化多行 JSON 文本 */
  到美化文本(缩进宽度: number = 2): string {
    return this.内部序列化(Math.max(1, Math.trunc(缩进宽度)), 0);
  }

  内部序列化(缩进宽度: number, 层级: number): string {
    if (this.字段表.size === 0) {
      return '{}';
    }
    const 子缩进: string = 缩进宽度 > 0 ? '\n' + ' '.repeat(缩进宽度 * (层级 + 1)) : '';
    const 尾缩进: string = 缩进宽度 > 0 ? '\n' + ' '.repeat(缩进宽度 * 层级) : '';
    const 键值分隔: string = 缩进宽度 > 0 ? ': ' : ':';
    const 项分隔: string = 缩进宽度 > 0 ? ',' + 子缩进 : ',';

    const 键值对文本: string[] = [];
    this.字段表.forEach((值: EJson值, 键: string) => {
      键值对文本.push(转义Json字符串(键) + 键值分隔 + 序列化Json值(值, 缩进宽度, 层级 + 1));
    });
    return '{' + 子缩进 + 键值对文本.join(项分隔) + 尾缩进 + '}';
  }
}
