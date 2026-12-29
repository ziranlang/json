import { labels, fixture } from "./transport-cases";

for (const label of labels) {
  const { text, run } = fixture(label);
  console.log("begin " + label);
  const result = run();
  console.log("end " + result.code);
  console.log(JSON.stringify([label, text, result]));
}
