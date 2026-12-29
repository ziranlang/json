import fs from "node:fs";

const rows = fs.readFileSync(0, "utf8").trim().split("\n");
for (const row of rows) {
  const [text, actual] = JSON.parse(row);
  let expected;
  try {
    const value = JSON.parse(text);
    expected =
      typeof value === "number" && (value === 0 || !Number.isFinite(value))
        ? String(1 / value) + "," + String(value)
        : JSON.stringify(value);
  } catch (error) {
    if (!(error instanceof SyntaxError)) {
      throw error;
    }
    expected = "invalid";
  }
  if (actual !== expected) {
    throw new Error(JSON.stringify([text, actual, expected]).slice(0, 250));
  }
}
console.log(rows.length, "portable JSON cases matched Node");
