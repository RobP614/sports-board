/** Fold a scorer name into text the B8 LED font can draw: A-Z 0-9 '-' and space, max 16 chars. */
export function b8Name(raw: string): string {
  return raw
    .trim()
    .replace(/^[A-Za-z]\.\s*/, "") // leading initial: "O. Power" -> "Power"
    .normalize("NFD")
    .replace(/[̀-ͯ]/g, "")
    .toUpperCase()
    .replace(/[^A-Z0-9\- ]/g, "")
    .trim()
    .slice(0, 16)
    .trim();
}
