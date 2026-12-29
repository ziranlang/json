import { read } from "../reader.c";
import { validate } from "../diagnostics.c";

const cases = [
  "null",
  "true",
  "false",
  "-0",
  "-0.0",
  "-1e-4000",
  "1e400",
  "-1e400",
  "5e-324",
  "1.7976931348623157e308",
  "9007199254740993",
  "-99999999",
  "268435456",
  "-268435457",
  "0.1",
  "3.141592653589793",
  '{"id":42,"name":"North","active":true,"tags":["A","B"]}',
  '{"a":1,"\\u0061":2,"__proto__":3,"x\\u0000y":4,"x":5}',
  '[{},[],[null,true,false,{"q":"\\\"\\/\\\\\\b\\t\\n\\f\\r"}]]',
  '"\\ud800a\\udfff"',
  '"\\ud83d\\ude00"',
  '"é中文😀"',
  '"\\u0000"',
  '"\\u0001"',
  '"\\u007f\\u07ff\\u0800\\uffff"',
  "NaN",
  "Infinity",
  "-Infinity",
  "-",
  "+1",
  "01",
  "1.",
  "1e+",
  "true false",
  '"bad\\x"',
  '"\\u00zz"',
  "[1,]",
  '{"a":1,}',
  '["😀",]',
  '"a\tb"',
  "[[]",
  "{",
  "\u00a0null",
  "\ufeff[]",
  "null\u0000",
  "[".repeat(512) + "0" + "]".repeat(512),

  '"' + "abcd".repeat(1100) + '\\n"'
];
for (const text of cases) {
  const result = read(text);
  const diagnostic = validate(text);
  if (result.code !== diagnostic.code || result.offset !== diagnostic.offset) {
    throw "diagnostic " + text;
  }
  const value = result.value;
  const output = !result.ok
    ? "invalid"
    : typeof value === "number" && (value === 0 || !Number.isFinite(value))
      ? String(1 / value) + "," + String(value)
      : JSON.stringify(value);
  console.log(JSON.stringify([text, output]));
}
const hooked = read('{"a":1.20,"a":-0}', {
  onNumber: (s: string) => s,
  onObject: (pairs: any) => pairs
});
if (JSON.stringify(hooked.value) !== '[["a","1.20"],["a","-0"]]') {
  throw "hooks";
}
if (read("[".repeat(513) + "0" + "]".repeat(513)).code !== "depth") {
  throw "depth";
}
const deep = read("[".repeat(512) + "[]" + "]".repeat(512));
if (!deep.ok) {
  throw deep.code;
}
let child = deep.value;
for (let i = 0; i < 512; i++) {
  child = child[0];
}
if (!Array.isArray(child) || child.length !== 0) {
  throw "empty at depth limit";
}
const special = read('{"items":[-0,1e400,-1e400,5e-324]}').value.items;
if (
  1 / special[0] !== -Infinity ||
  special[1] !== Infinity ||
  special[2] !== -Infinity ||
  special[3] !== 5e-324
) {
  throw "nested numbers";
}
const raw = read('{"__proto__":{"polluted":true},"constructor":1}').value;
if (
  raw.polluted !== undefined ||
  raw.__proto__.polluted !== true ||
  raw.constructor !== 1
) {
  throw "own keys";
}

// Force the streaming reader even for short inputs and compare its diagnostics
// with the independent UTF-16 scanner. Check the default dispatch threshold too.
const prefix = "[0,-0,1,-23,999999999999999,1000000000000001,1.5,2e-3,";
for (const suffix of [
  "true]",
  "false]",
  "null]",
  "tru]",
  "fals]",
  "nul]",
  "01]",
  "-]",
  "-",
  "1e+]",
  "1.]",
  "]",
  '"é😀",]',
  '"\\u12',
  '"\\ud800",]',
  '"a\\n\\t\\\\b"]'
]) {
  for (const size of [0, 4084, 4085]) {
    const padding = size ? size - prefix.length - suffix.length : 0;
    const text = " ".repeat(padding) + prefix + suffix;
    const streamed = read(text, {});
    const plain = read(text);
    const expected = validate(text);
    for (const result of [streamed, plain]) {
      if (result.offset !== expected.offset || result.code !== expected.code) {
        throw suffix;
      }
      if (result.ok && 1 / result.value[1] !== -Infinity) {
        throw "negative zero";
      }
    }
    if (JSON.stringify(streamed.value) !== JSON.stringify(plain.value)) {
      throw suffix;
    }
    console.log(
      JSON.stringify([text, streamed.ok ? JSON.stringify(streamed.value) : "invalid"])
    );
  }
}
const seen: string[] = [];
const failed = read("[0,-0,1.00,-2E+3,123456789012345678901,1e+]", {
  onNumber: (raw: string, integer: boolean) => {
    seen.push(raw + (integer ? "i" : "f"));
    return raw;
  }
});
if (failed.ok || seen.join(",") !== "0i,-0i,1.00f,-2E+3f,123456789012345678901i,1i") {
  throw "partial number callbacks";
}
const literal = read("[-Infinity,-0,1]", { literals: ["-Infinity"] });
if (
  !literal.ok ||
  literal.value[0] !== "-Infinity" ||
  1 / literal.value[1] !== -Infinity
) {
  throw "literal precedence";
}

// All of the following inputs cross the byte and UTF-16 offset paths.
for (const text of [
  '["😀",1,]',
  '["é",-.1]',
  '["😀",?,' + '"é"'.repeat(256) + "]",
  '[1,2,"😀", "\\u0x00"]',
  "[0,-0,1,2,3,4,5,6,7,8,9,]",
  "[1, 2,-3,4,5,6,7,8,9,10]",
  "[1,2,3.4e2,5]",
  "[1,2,-0.0e1,5]",
  "[1,2,3,true,null,{}]",
  "[1,2,03]",
  "[1,2,-]",
  "[1,2,3,",
  "[1,2,3,4e+]",
  "[1,2,3,4.5.6]",
  "[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20]"
]) {
  const streamed = read(text, {});
  const expected = validate(text);
  if (streamed.offset !== expected.offset || streamed.code !== expected.code) {
    throw "offset " + text;
  }
  console.log(
    JSON.stringify([text, streamed.ok ? JSON.stringify(streamed.value) : "invalid"])
  );
}

// A truncated C string and a replacement for a lone surrogate both require
// exact reconstruction, including when the preceding bytes are not ASCII.
for (const head of ["", "é😀", "\ufffd", "北".repeat(1500), "x".repeat(5000)]) {
  for (const tail of [
    "\ud800",
    "\udfff",
    "\ud800\ud800",
    "\0",
    "\0😀\0\udfff",
    "\ud800\0"
  ]) {
    const payload = head + tail + "end";
    const text = '["' + payload + '",2]';
    let calls = 0;
    const extended = read(text, {
      allowControls: true,
      onNumber: (raw: string) => {
        calls++;
        return raw;
      }
    });
    if (!extended.ok || extended.value[0] !== payload || calls !== 1) {
      throw "exact units";
    }
    const result = read(text, {});
    const diagnostic = validate(text);
    if (result.code !== diagnostic.code || result.offset !== diagnostic.offset) {
      throw "control offset";
    }
    console.log(
      JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
    );
  }
}

// Repeated escaped spans must match through the closing quote. Force cache
// collisions, truncated second values, and both sides of the size limit.
for (const width of [0, 1, 57, 58, 59, 61, 62, 63, 64]) {
  const item = '"' + "a".repeat(width) + "\\n";
  for (const end of ['"]', 'longer"]', '\\t"]', '\\x"]', "", "\\"]) {
    const text = "[" + item + '",' + item + end;
    const result = read(text, {});
    const expected = validate(text);
    if (result.offset !== expected.offset || result.code !== expected.code) {
      throw "shared prefix";
    }
    console.log(
      JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
    );
  }
}
for (const tail of [
  "",
  "0",
  "00",
  "000",
  "aBcD",
  "FfFf",
  "0g00",
  "000/",
  "000:",
  "000@",
  "000G",
  "00é0",
  "d800\\u",
  "DBFF\\uDFFF",
  "DC00",
  "0000"
]) {
  const text = '["a\\n","i\\t","a\\n","\\u' + tail + '"]';
  const result = read(text, {});
  const expected = validate(text);
  if (result.offset !== expected.offset || result.code !== expected.code) {
    throw "hex";
  }
  console.log(
    JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
  );
}

// Vary the byte lane of each delimiter and cross the escape buffer boundary
// with multibyte characters before and after the escape.
for (const pad of [0, 1, 2, 3, 1007, 1019, 1020, 1021, 1024, 2049]) {
  const body = "é北🍵" + "x".repeat(pad);
  for (const tail of [
    '"}',
    "\\n" + body + '\\ud83d\\ude00"}',
    '\\t\ud800"}',
    '\ufffd\udfff"}',
    '\u001f"}',
    '\\u0xz0"}',
    "\\",
    ""
  ]) {
    const text = '{"北🍵":"' + body + tail;
    const parsed = read(text, {});
    const expected = validate(text);
    if (parsed.offset !== expected.offset || parsed.code !== expected.code) {
      throw "Unicode diagnostic";
    }
    console.log(
      JSON.stringify([text, parsed.ok ? JSON.stringify(parsed.value) : "invalid"])
    );
  }
}

// Predicted compact keys must match through the quote and colon. Complete
// integer arrays can be nested, or switch to the general grammar mid-run.
for (const text of [
  '[{"ab":1,"abc":2,"abcd":3,"abcde":4,"abcdef":5},{"ab":0,"abc":1,"abcd":2,"abcde":3,"abcdef":4}]',
  '[{"ab":1},{"abc":2},{"ab" : 3},{"ab":\n4},{"ab":5,"ab":6}]',
  '[{"ab":1},{"ab":',
  '[{"ab":1},{"ab" 4}]',
  '[{"ab":1},{"ab":2,}]',
  '[{"ab":1},{"ab":2,"__proto__":[1,-2],"next":4}]',
  '[{"id":[1,-2],"next":[-0]},{"id":[3,-4],"next":[0,-1,2e4]}]',
  "[[1,2],[-0,-1,2],[-3.5],[1,2,3, 4],[5,6,7 ,8]]",
  "[[1,2],[-0,]]",
  "[[1,2],[-]]",
  "[1,2]3",
  "[1,2,03]",
  "[1,2,3-4]",
  "[1,2,1234567890123456]",
  "[1,-2,3e-]",
  "[1,2,-0.25]",
  "[1,-2,3] ",
  "[".repeat(512) + "1,-2" + "]".repeat(512)
]) {
  const result = read(text, {});
  const expected = validate(text);
  if (result.code !== expected.code || result.offset !== expected.offset) {
    throw "compact syntax";
  }
  console.log(
    JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
  );
}
if (1 / read("[1,-0]", {}).value[1] !== -Infinity) {
  throw "final signed zero";
}
if (read("[".repeat(513) + "1" + "]".repeat(513), {}).code !== "depth") {
  throw "compact depth";
}
for (let lane = 0; lane < 32; lane++) {
  const head = '["' + "x".repeat(32 + lane);
  for (const tail of [
    '",123456789]',
    '\\n🍵",123456789]',
    String.fromCharCode(lane) + '",123456789]'
  ]) {
    const text = head + tail;
    const result = read(text, {});
    const expected = validate(text);
    if (result.code !== expected.code || result.offset !== expected.offset) {
      throw "pair scan";
    }
    console.log(
      JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
    );
  }
}

// The small-document tree path sees keys after both separators and opening
// braces. Include padded numbers and strings that grow the output buffer.
for (const text of [
  ' \t{\r\n "first" \t: [ 1 , -0 , 4.5e-2 ] , "last" : { } } \r',
  '{"a"\u000b:1}',
  '{"a" :\u00a01}',
  "[1,\u000c2]",
  '{"a":1, }',
  '{"a":1, "b" : 2, "a":3}',
  "{" + '"a":0,'.repeat(335) + '"end":"' + "é".repeat(256) + '"}',
  '["' + "x".repeat(1200) + "\\t" + "北".repeat(640) + '",-123.25e3]',
  "[" + "0,".repeat(1200) + "12345678901234567890.125]"
]) {
  const result = read(text);
  const expected = validate(text);
  if (result.code !== expected.code || result.offset !== expected.offset) {
    throw "tree syntax";
  }
  console.log(
    JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
  );
}

// Reusing a frame between adjacent object siblings must preserve the outer
// array, the original depth limit, duplicate keys and precise failures.
for (const text of [
  '[{"a":{}},{"b":[{"v":1},{"v":2}]},{"c":[],"c":3}]',
  '[{"a":1},{},{"a":2},null,{"a":3},{"a":4}]',
  '{"items":[{"a":1},{"__proto__":2},{"a":3}],"after":false}',
  '[[{"a":1},{"a":2}],[{"a":3},{"a":4}]]',
  '[{"a":1}, {"b":2},{ "c":3}]',
  '[{"a":1},{"',
  '[{"a":1},{"b":}]',
  '[{"a":1},{"b":2,}]',
  '{"a":{"x":1},{"y":2}}',
  "[".repeat(511) + '{"i":0},{"i":1}' + "]".repeat(511)
]) {
  const result = read(text, {});
  const expected = validate(text);
  if (result.code !== expected.code || result.offset !== expected.offset) {
    throw "sibling object";
  }
  console.log(
    JSON.stringify([text, result.ok ? JSON.stringify(result.value) : "invalid"])
  );
}
// Node accepts deeper inputs. The portable adapter caps pending frames at 512.
const deepSibling = "[".repeat(511) + '{"i":0},{"i":[2]}' + "]".repeat(511);
const overflowSibling = read(deepSibling, {});
if (
  overflowSibling.code !== "depth" ||
  overflowSibling.offset !== validate(deepSibling).offset
) {
  throw "sibling depth";
}
