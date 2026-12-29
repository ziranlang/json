import fs from "node:fs";
import { decode } from "../../../src/zx/format.ts";
import { installReader } from "../../../src/zx/reader.ts";
import reader from "../../../build/zx-reader.wasm";
import { Runtime } from "../../../src/platform/web/runtime.ts";

installReader(reader);
const program = decode(fs.readFileSync(process.argv[2]));
const counts = new Uint32Array(program.functions.length);
for (const [i, fn] of program.functions.entries()) {
  fn.code = new Proxy(fn.code, {
    get(code, key) {
      if (key !== "length") {
        counts[i]++;
      }
      return code[key];
    }
  });
}
let label;
await new Runtime(program, {
  write(text) {
    if (text.startsWith("begin ")) {
      label = text.slice(6);
      counts.fill(0);
    } else if (text.startsWith("end ")) {
      const ranked = Array.from(counts, (n, i) => [
        program.strings[program.functions[i].name],
        n
      ]).sort((a, b) => b[1] - a[1]);
      console.error(
        label,
        counts.reduce((s, n) => s + n, 0),
        ranked
          .slice(0, 6)
          .map((pair) => pair.join("="))
          .join(" ")
      );
    } else {
      console.log(text);
    }
  }
}).start();
