// Every string field includes the row number. Vary description lengths and
// the position of escapes so adjacent fields never share an encoded span.
function records(count: number, kind: string) {
  const rows: string[] = [];
  for (let i = 0; i < count; i++) {
    const title = '"Report ' + i + '"';
    const phrase = "東京 " + i + " · café · صباح الخير · 🍵 ";
    const description = phrase.repeat(1 + (i % 5));
    const coordinates =
      ',"point":[' +
      i +
      "," +
      (-i - 1) +
      '],"active":' +
      (i % 2 === 0) +
      ',"rating":' +
      i +
      ".25";
    let body = description;
    if (kind === "ascii") {
      body = ("Observation " + i + " at station. ").repeat(1 + (i % 5));
    }
    if (kind === "long") {
      body = phrase.repeat(32 + (i % 7));
    }
    if (kind === "escaped") {
      body = "Line " + i + "\\n\\u00e9\\tentry " + 2 * i;
    }
    if (kind === "mixed") {
      body = description + "\\n" + i + "\\t" + phrase;
    }
    rows.push(
      '{"id":' +
        i +
        ',"title":' +
        title +
        ',"body":"' +
        body +
        '"' +
        (kind === "mixed" ? coordinates : "") +
        "}"
    );
  }
  return "[" + rows.join(",") + "]";
}

export const distinct = [
  ["ascii", records(160, "ascii")],
  ["unicode", records(160, "unicode")],
  ["long", records(24, "long")],
  ["escaped", records(256, "escaped")],
  ["mixed", records(128, "mixed")],
  ["small", records(3, "mixed")]
];
