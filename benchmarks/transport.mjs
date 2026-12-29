import fs from "node:fs";
import assert from "node:assert/strict";

let count = 0;
for (const line of fs.readFileSync(0, "utf8").split("\n")) {
  if (!line.startsWith("[")) {
    continue;
  }
  count++;
  const [label, text, result] = JSON.parse(line);
  if (result.code !== "ok") {
    assert.throws(() => JSON.parse(text), SyntaxError);
    assert.equal(result.offset, text.lastIndexOf(","));
    assert.equal(result.record, undefined);
    continue;
  }
  assert.equal(result.offset, text.length);
  const convert = label === "callback" || label === "both";
  const records = new WeakMap();
  let root;
  const expected = JSON.parse(text, function (key, value, context) {
    if (convert && typeof value === "number") {
      value = context.source;
    }
    const children = records.get(value) ?? {};
    root = [value, Object.hasOwn(context, "source") ? context.source : children];
    if (!records.has(this)) {
      records.set(this, Object.create(null));
    }
    records.get(this)[key] = root;
    return value;
  });
  const actual =
    label === "callback" || label === "chunks" ? result.value : result.record;
  const wanted = label === "callback" || label === "chunks" ? expected : root;
  assert.deepEqual(actual, JSON.parse(JSON.stringify(wanted)));
}
assert.ok(count >= 4);
console.log(count, "outputs matched Node");
