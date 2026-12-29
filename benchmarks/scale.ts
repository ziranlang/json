import { read } from "../reader.c";
import { monotonicMilliseconds } from "../../time/clock.c";
import { docs } from "./documents";

const escaped = docs[3][1];
const mixed = docs[2][1];
const unique: string[] = [];
for (let i = 0; i < 512; i++) {
  unique.push(
    '{"id":' + i + ',"title":"Log ' + i + "\\n\\u00e9\\tline " + 2 * i + '","ok":true}'
  );
}
const large = "[" + unique.join(",") + "]";
const prefix = '"' + "hello world ".repeat(1600);
for (const [label, text] of [
  ["join", escaped],
  ["plain", escaped],
  ["chunks", escaped],
  ["distinct", large],
  ["mixed", mixed],
  ["triple", "[" + [mixed, mixed, mixed].join(",") + "]"],
  ["nul", prefix + '\x00end"'],
  ["lone", prefix + '\ud800end"']
]) {
  const chunks: string[] = [];
  for (let i = 0; i < text.length; i += 31) {
    chunks.push(text.slice(i, i + 31));
  }
  function run() {
    if (label === "join") {
      return chunks.join("").length;
    }
    return read(label === "chunks" ? chunks.join("") : text).offset;
  }
  const result = read(label === "chunks" ? chunks.join("") : text);
  if (chunks.join("") !== text) {
    throw label;
  }
  console.log(JSON.stringify([label, text, result]));
  for (let trial = -1; trial < 5; trial++) {
    let sum = 0;
    const start = monotonicMilliseconds();
    const batch = label === "join" ? 1200 : 12;
    for (let n = 0; n < batch; n++) {
      sum += run();
    }
    const elapsed = monotonicMilliseconds() - start;
    if (sum !== batch * result.offset) {
      throw label;
    }
    if (trial >= 0) {
      console.log(label, (elapsed * 12) / batch);
    }
  }
}
