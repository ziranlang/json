import { monotonicMilliseconds } from "../../time/clock.c";
import { labels, fixture } from "./transport-cases";

for (const label of labels) {
  const { text, run } = fixture(label);
  const result = run();
  console.log(JSON.stringify([label, text, result]));
  for (let trial = -1; trial < 5; trial++) {
    let total = 0;
    const start = monotonicMilliseconds();
    for (let i = 0; i < 12; i++) {
      total += run().offset;
    }
    const elapsed = monotonicMilliseconds() - start;
    if (total !== text.length * 12) {
      throw label;
    }
    if (trial >= 0) {
      console.log(label, elapsed);
    }
  }
}
