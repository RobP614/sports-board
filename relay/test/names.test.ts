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
});
