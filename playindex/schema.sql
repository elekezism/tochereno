-- PlayIndex D1 schema. Apply with:
--   npx wrangler d1 execute playindex --remote --file=schema.sql

-- One row per visitor per game per day = a "play" (deduplicated clicks).
CREATE TABLE IF NOT EXISTS clicks (
  game_id TEXT NOT NULL,
  day     TEXT NOT NULL,          -- YYYY-MM-DD (UTC)
  voter   TEXT NOT NULL,          -- salted hash, never the raw IP
  PRIMARY KEY (game_id, day, voter)
);
CREATE INDEX IF NOT EXISTS clicks_day ON clicks(day);

-- One rating per visitor per game; re-rating overwrites.
CREATE TABLE IF NOT EXISTS ratings (
  game_id TEXT NOT NULL,
  voter   TEXT NOT NULL,
  stars   INTEGER NOT NULL CHECK (stars BETWEEN 1 AND 5),
  updated TEXT NOT NULL DEFAULT (datetime('now')),
  PRIMARY KEY (game_id, voter)
);

CREATE TABLE IF NOT EXISTS reports (
  id      INTEGER PRIMARY KEY AUTOINCREMENT,
  game_id TEXT,                   -- NULL = general removal request
  reason  TEXT NOT NULL,
  details TEXT,
  voter   TEXT NOT NULL,
  created TEXT NOT NULL DEFAULT (datetime('now'))
);

CREATE TABLE IF NOT EXISTS submissions (
  id          INTEGER PRIMARY KEY AUTOINCREMENT,
  title       TEXT NOT NULL,
  url         TEXT NOT NULL,
  description TEXT,
  genre       TEXT,
  contact     TEXT,
  voter       TEXT NOT NULL,
  status      TEXT NOT NULL DEFAULT 'pending',
  created     TEXT NOT NULL DEFAULT (datetime('now'))
);

-- One like per visitor per game; unliking deletes the row.
CREATE TABLE IF NOT EXISTS likes (
  game_id TEXT NOT NULL,
  voter   TEXT NOT NULL,
  created TEXT NOT NULL DEFAULT (datetime('now')),
  PRIMARY KEY (game_id, voter)
);

-- Results of the scheduled link check. A game with fails >= 2 is hidden
-- from lists until a check succeeds again.
CREATE TABLE IF NOT EXISTS link_health (
  game_id TEXT PRIMARY KEY,
  status  INTEGER,                -- last HTTP status (0 = network error / timeout)
  fails   INTEGER NOT NULL DEFAULT 0,
  checked TEXT,
  last_ok TEXT
);
