import { retained } from "./retained.c";
import { read } from "../reader.c";

const inputs = [
  "-0",
  "1.000e+03",
  "9007199254740993",
  '"\\ud800"',
  '"\ud800"',
  '{"a":2,"\\u0061":-0.00,"__proto__":1,"constructor":{},"toString":[]}',
  '[null,false,true,{},[],["🍵","咖啡","a\\u0000b","\\ud83d\\ude00"]]',
  '{"nested":[1,2,{"x":-3E+04}],"tail":"\\n"}',
  '["🍵",1.5e-3,]',
  '{"name":"🍵","a":-0,}'
];
for (const text of inputs) {
  const plain = retained(text);
  if (text === "-0" && 1 / plain.record[0] !== -Infinity) {
    throw "zero";
  }
  console.log(JSON.stringify(["retained", text, plain]));
  const both = retained(text, (s: string) => {
    const inner = retained('{"__proto__":4,"a":3}');
    if (inner.record[1].a[1] !== "3") {
      throw "nested read";
    }
    return s;
  });
  console.log(JSON.stringify(["both", text, both]));
  for (let at = 0; at <= text.length; at++) {
    const joined = [text.slice(0, at), "", text.slice(at)].join("");
    if (joined !== text) {
      throw "chunk split " + at;
    }
    const parsed = read(joined);
    if (parsed.offset !== plain.offset || parsed.code !== plain.code) {
      throw "diagnostic";
    }
    console.log(JSON.stringify(["chunks", text, parsed]));
  }
}
let sets = 0;
const after = retained('{"guard":1,"other":2}', (s: string) => {
  if (s === "1") {
    Object.defineProperty(Object.prototype, "guard", {
      set(_value: any) {
        sets++;
      },
      configurable: true
    });
  }
  return s;
});
delete (Object.prototype as any).guard;
if (sets || after.record[0].guard !== "1" || after.record[1].guard[1] !== "1") {
  throw "inherited setter";
}
