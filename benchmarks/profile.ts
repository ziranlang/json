import { read } from "../reader.c";
import { docs, hooks } from "./documents";

for (const [label, text] of docs) {
  console.log("begin " + label);
  const result = read(text, label === "stream" ? hooks : undefined);
  console.log("end " + result.code);
  console.log(JSON.stringify([label, text, result.ok, result.offset, result.value]));
}
