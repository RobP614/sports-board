/** Headers for every upstream NHL/ESPN-NHL fetch. api-web.nhle.com answers 429 to requests with no User-Agent, and Workers send none by default. */
export const UPSTREAM_HEADERS = {
  "User-Agent": "Mozilla/5.0 (compatible; sports-board-relay/0.1)",
  Accept: "application/json",
};
