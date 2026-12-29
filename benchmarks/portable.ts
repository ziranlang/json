import { read } from "../reader.c";
import { monotonicMilliseconds } from "../../time/clock.c";

function measure(text: string, count: number) {
  for (let trial = -1; trial < 5; trial++) {
    let total = 0;
    const start = monotonicMilliseconds();
    for (let i = 0; i < count; i++) {
      const result = read(text);
      if (!result.ok) {
        throw result.code;
      }
      total += result.offset;
    }
    const elapsed = monotonicMilliseconds() - start;
    if (total !== count * text.length) {
      throw "offset";
    }
    if (trial >= 0) {
      console.log(text.length, (elapsed * 1000000) / count);
    }
  }
  console.log(JSON.stringify(read(text).value));
}

const small = '{"id":42,"name":"North","active":true,"tags":["A","B"]}';
const escaped = '{"id":-17,"name":"a\\n\\t\\u00e9\\\"","items":[true,false,null,0.25]}';
measure(small, 4000);
measure(escaped, 4000);
measure("[" + (small + ",").repeat(255) + small + "]", 24);
