import { read } from "../reader.c";
import { monotonicMilliseconds } from "../../time/clock.c";
import { docs, hooks } from "./documents";

for (const [label, text] of docs) {
  const options = label === "stream" ? hooks : undefined;
  const count = 12;
  for (let trial = -1; trial < 5; trial++) {
    let total = 0;
    const start = monotonicMilliseconds();
    for (let i = 0; i < count; i++) {
      const result = read(text, options);
      total += result.offset;
    }
    const elapsed = monotonicMilliseconds() - start;
    if (total !== count * (label === "invalid" ? text.length - 2 : text.length)) {
      throw label;
    }
    if (trial >= 0) {
      console.log(label, elapsed);
    }
  }
  const result = read(text, options);
  console.log(JSON.stringify([label, text, result.ok, result.offset, result.value]));
}
