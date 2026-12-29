function rows(row: string, n: number) {
  return "[" + (row + ",").repeat(n - 1) + row + "]";
}

const plain = '{"id":42,"name":"North","active":true,"tags":["A","B"]}';
const mixed =
  '{"id":123,"temp":-25.375,"rate":1.25e-3,"active":false,"note":null,"position":[0,80,-2],"station":"North"}';
const escaped =
  '{"id":23,"path":"a\\n\\t\\u00e9\\\"b","note":"\\ud83d\\ude00\\u0000\\\\","s":"café"}';
export const docs = [
  ["integers", rows("0,1,-123,1000,42,7,123456", 384)],
  ["records", rows(plain, 256)],
  ["mixed", rows(mixed, 192)],
  ["escaped", rows(escaped, 192)],
  ["invalid", rows(mixed, 192).slice(0, -1) + ",]"],
  ["stream", rows(mixed, 128)]
];
export const hooks = { onNumber: (s: string) => s };
