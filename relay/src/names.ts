const FOLD: Record<string, string> = { Ø: "O", Æ: "AE", Ł: "L", Đ: "D", Þ: "TH", Œ: "OE" };

/** Fold a scorer name into text the B8 LED font can draw: A-Z 0-9 '-' and space, max 16 chars. */
export function b8Name(raw: string): string {
  return raw
    .trim()
    .replace(/^(?:[A-Za-z]\.\s*)+/, "") // leading initials: "O. Power", "J.T. Miller"
    .normalize("NFD")
    .replace(/[̀-ͯ]/g, "")
    .toUpperCase() // also folds ß -> SS
    .replace(/[ØÆŁĐÞŒ]/g, (c) => FOLD[c])
    .replace(/[^A-Z0-9\- ]/g, "")
    .trim()
    .slice(0, 16)
    .trim();
}
