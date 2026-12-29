import fs from "node:fs";
import assert from "node:assert/strict";

const rows = fs.readFileSync(0, "utf8").trim().split("\n");
const labels = rows.map((row) => JSON.parse(row)[0]);
if (labels[0] === "ascii") {
  assert.deepEqual(labels, ["ascii", "unicode", "long", "escaped", "mixed", "small"]);
} else {
  assert.deepEqual(labels, [
    "join",
    "plain",
    "chunks",
    "distinct",
    "mixed",
    "triple",
    "nul",
    "lone"
  ]);
}
for (const row of rows) {
  const [label, text, result] = JSON.parse(row);
  if (label === "nul") {
    assert.throws(() => JSON.parse(text), SyntaxError);
    assert.equal(result.code, "control");
    assert.equal(result.offset, text.indexOf("\x00"));
  } else {
    assert.equal(result.ok, true);
    assert.equal(result.offset, text.length);
    assert.deepEqual(result.value, JSON.parse(text));
  }
}
console.log(rows.length, "scale outputs matched Node");
