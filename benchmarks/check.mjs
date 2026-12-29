import fs from "node:fs";
import assert from "node:assert/strict";

const rows = fs
  .readFileSync(0, "utf8")
  .trim()
  .split("\n")
  .filter((line) => line.startsWith("["));
assert.equal(rows.length, 6);
for (const row of rows) {
  const [label, text, ok, offset, value] = JSON.parse(row);
  if (label === "invalid") {
    assert.throws(() => JSON.parse(text), SyntaxError);
    assert.equal(ok, false);
    assert.equal(offset, text.length - 2);
  } else {
    const expected = JSON.parse(
      text,
      label === "stream"
        ? (_, v, ctx) => (typeof v === "number" ? ctx.source : v)
        : undefined
    );
    assert.equal(ok, true);
    assert.equal(offset, text.length);
    assert.deepEqual(value, expected);
  }
}
console.log(rows.length, "large documents checked against Node");
