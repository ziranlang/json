import { read } from "../reader.c";
import { monotonicMilliseconds } from "../../time/clock.c";
import { distinct } from "./distinct-data";

for (const [label, text] of distinct) {
  const result = read(text);
  console.log(JSON.stringify([label, text, result]));
  const batch = label === "small" ? 240 : 12;
  for (let trial = -1; trial < 5; trial++) {
    let sum = 0;
    const start = monotonicMilliseconds();
    for (let i = 0; i < batch; i++) {
      sum += read(text).offset;
    }
    const elapsed = monotonicMilliseconds() - start;
    if (sum !== text.length * batch) {
      throw label;
    }
    if (trial >= 0) {
      console.log(label, (elapsed * 12) / batch);
    }
  }
}
