-- bkos-relay (D1): boten, wie erbij mag, koppelcodes
CREATE TABLE IF NOT EXISTS boten (
  id          TEXT PRIMARY KEY,      -- boot-id (32 hex, door de boordcomputer zelf gemaakt)
  geheim_hash TEXT NOT NULL,         -- sha256(apparaatgeheim), het geheim zelf staat alleen op de boordcomputer
  naam        TEXT DEFAULT '',
  online      INTEGER DEFAULT 0,
  gezien      INTEGER DEFAULT 0,     -- ms
  aangemaakt  INTEGER DEFAULT 0
);
CREATE TABLE IF NOT EXISTS leden (
  boot   TEXT NOT NULL,
  uid    TEXT NOT NULL,              -- Firebase-uid (Google-account)
  email  TEXT DEFAULT '',
  niveau TEXT NOT NULL DEFAULT 'eigenaar',   -- eigenaar | deler | loge | gast
  sinds  INTEGER DEFAULT 0,
  PRIMARY KEY (boot, uid)
);
CREATE TABLE IF NOT EXISTS codes (
  code TEXT PRIMARY KEY,
  boot TEXT NOT NULL,
  tot  INTEGER NOT NULL              -- ms
);
CREATE TABLE IF NOT EXISTS pogingen (   -- koppelpogingen per account (tegen raden)
  uid TEXT NOT NULL,
  t   INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS leden_uid ON leden(uid);
CREATE TABLE IF NOT EXISTS fouten (   -- geweigerde app-verzoeken met reden (diagnose)
  t INTEGER NOT NULL, pad TEXT, reden TEXT, info TEXT
);
CREATE TABLE IF NOT EXISTS spraak (   -- spraakbediening (Siri/Google) per boot, los van PIN en Google-inlog
  boot         TEXT PRIMARY KEY,
  aan          INTEGER NOT NULL DEFAULT 0,   -- uitzetknop in BKOS Online connect; uit = relay weigert
  sleutel_hash TEXT,                         -- sha256(spraaksleutel); NULL = ingetrokken
  gemaakt      INTEGER DEFAULT 0,            -- ms
  gebruikt     INTEGER DEFAULT 0             -- ms, laatste geslaagde doorgifte
);
CREATE UNIQUE INDEX IF NOT EXISTS spraak_hash ON spraak(sleutel_hash);
