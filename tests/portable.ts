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
