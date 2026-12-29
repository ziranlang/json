// The host keeps -0 and rejects nonfinite numbers. Use non-index keys so
// JavaScript enumeration and raw storage order agree.
function check(source) {
  let result = "";
  try {
    const value = JSON.parse(source);
    if (typeof value !== "number" || Number.isFinite(value)) {
      result = Object.is(value, -0) ? "-0" : JSON.stringify(value);
    }
  } catch (e) {
    if (!(e instanceof SyntaxError)) {
      throw e;
    }
  }
  process.stdout.write(`${source}\n${result}\n`);
}

for (const token of [
  "-0.00e+10",
  "-1e-999",
  "1e400",
  "5e-324",
  "1.7976931348623157e308",
  "1.7976931348623159e308",
  "01",
  "-.1",
  "1.e2",
  "+1",
  "1e-",
  "1e+2x",
  "true false",
  "[1,]",
  '{"k":1,}',
  "\u00a0null",
  "\ufeff[]",
  '"\\x00"',
  '"\\u00zz"',
  '"\\ud800a\\udfff"',
  '"\\ud83d\\ude00"',
  '"\\/\\b\\f\\r\\t\\n"',
  '"a\tb"',
  '"a\\u0000b"',
  '"é中文😀"'
]) {
  check(token);
}
for (const digits of [
  "0",
  "1",
  "123456789012345",
  "9007199254740991",
  "9007199254740992",
  "9007199254740993",
  "9999999999999999",
  "10000000000000001"
]) {
  for (let e = -24; e <= 24; e++) {
    check(`${digits}e${e}`);
  }
}
for (const n of [63, 64, 65, 128, 129, 257]) {
  const fields = Array.from({ length: n }, (_, i) => `"key${i}":${i}`).join(",");
  const obj = `{${fields},"\\u006bey0":-1,"__proto__":2,"x\\u0000":3,"x":4,"x\\u0000":5}`;
  check(`{${fields},"child":${obj},"key1":false}`);
  check(`{${fields},"child":${obj.slice(0, -1)},}`);
}
for (const n of [
  0,
  1,
  9,
  10,
  99,
  100,
  999999999999999,
  1000000000000000,
  1767001234567890,
  Number.MAX_SAFE_INTEGER,
  2 ** 53,
  2 ** 53 + 2
]) {
  check(JSON.stringify([n, -n, { id: n, name: "North" }]));
}
for (let length = 248; length < 260; length++) {
  check(JSON.stringify("a".repeat(length)));
  check(JSON.stringify(["x".repeat(length), '\n"\\\u0000', "😀", -17]));
}
