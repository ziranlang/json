import { retained } from "../tests/retained.c";
import { read } from "../reader.c";
import { docs, hooks } from "./documents";

const mixed = docs[5][1];
const escaped = docs[3][1];
const pieces: string[] = [];
for (let i = 0; i < escaped.length; i += 31) {
  pieces.push(escaped.slice(i, i + 31));
}
export const labels = ["chunks", "retained", "callback", "both"];

export function fixture(label: string) {
  const text = label === "chunks" ? escaped : mixed;
  function run() {
    if (label === "chunks") {
      return read(pieces.join(""));
    }
    if (label === "callback") {
      return read(text, hooks);
    }
    return retained(text, label === "both" ? hooks.onNumber : undefined);
  }
  return { text, run };
}
