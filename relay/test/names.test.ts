import { describe, expect, it } from "vitest";
import { b8Name } from "../src/names";

describe("names", () => {
  it("who_folding", () => {
    expect(b8Name("Lekkerimäki")).toBe("LEKKERIMAKI");
    expect(b8Name("O'Connor")).toBe("OCONNOR");
    expect(b8Name("Nugent-Hopkins")).toBe("NUGENT-HOPKINS");
    expect(b8Name("O. Power")).toBe("POWER");
    expect(b8Name("Z. Benson")).toBe("BENSON");
    expect(b8Name("")).toBe("");
    expect(b8Name("Abcdefghijklmnopqrs")).toBe("ABCDEFGHIJKLMNOP");
  });

  it("dotted_initials", () => {
    expect(b8Name("J.T. Miller")).toBe("MILLER");
    expect(b8Name("J.J. Peterka")).toBe("PETERKA");
    expect(b8Name("T.J. Brodie")).toBe("BRODIE");
    expect(b8Name("Van Riemsdyk")).toBe("VAN RIEMSDYK");
  });

  it("non_decomposing_letters", () => {
    expect(b8Name("Ødegaard")).toBe("ODEGAARD");
    expect(b8Name("Kępa")).toBe("KEPA");
    expect(b8Name("Strøm")).toBe("STROM");
    expect(b8Name("Łukasz")).toBe("LUKASZ");
    expect(b8Name("Æ ß Đ Þ Œ")).toBe("AE SS D TH OE");
  });
});
