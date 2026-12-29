import { read } from "../reader.c";
import { distinct } from "./distinct-data";

for (const [label, text] of distinct) {
  console.log("begin " + label);
  const result = read(text);
  console.log("end " + result.code);
  console.log(JSON.stringify([label, text, result]));
}
