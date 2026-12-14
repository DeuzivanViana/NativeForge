// A small shop database to try Strata on: customers, products, orders and their lines, with
// foreign keys, indexes, a view, a trigger, a STRICT table and a blob column. The rows are made
// by recursive CTEs inside SQLite (with random() for variety), so the file is built in a fraction
// of a second.
#include <cstdio>

#include "strata.h"

namespace strata {

namespace {

const char* const kSampleSql = R"SQL(
PRAGMA journal_mode = DELETE;
PRAGMA user_version = 3;
PRAGMA application_id = 0x53545241;  -- 'STRA'
BEGIN;

CREATE TABLE customers (
    id         INTEGER PRIMARY KEY,
    name       TEXT NOT NULL,
    email      TEXT NOT NULL UNIQUE,
    country    TEXT NOT NULL DEFAULT 'BR',
    created_at TEXT NOT NULL
);

CREATE TABLE products (
    id          INTEGER PRIMARY KEY,
    sku         TEXT NOT NULL UNIQUE,
    name        TEXT NOT NULL,
    price_cents INTEGER NOT NULL CHECK (price_cents >= 0),
    stock       INTEGER NOT NULL DEFAULT 0,
    thumbnail   BLOB
) STRICT;

CREATE TABLE orders (
    id          INTEGER PRIMARY KEY,
    customer_id INTEGER NOT NULL REFERENCES customers(id) ON DELETE CASCADE,
    created_at  TEXT NOT NULL,
    status      TEXT NOT NULL CHECK (status IN ('open', 'paid', 'shipped', 'cancelled'))
);

CREATE TABLE order_items (
    order_id    INTEGER NOT NULL REFERENCES orders(id) ON DELETE CASCADE,
    product_id  INTEGER NOT NULL REFERENCES products(id),
    quantity    INTEGER NOT NULL CHECK (quantity > 0),
    price_cents INTEGER NOT NULL,
    PRIMARY KEY (order_id, product_id)
) WITHOUT ROWID;

CREATE TABLE audit_log (
    id      INTEGER PRIMARY KEY,
    at      TEXT NOT NULL DEFAULT (datetime('now')),
    message TEXT NOT NULL
);

CREATE INDEX orders_by_customer ON orders(customer_id, created_at);
CREATE INDEX orders_open ON orders(created_at) WHERE status = 'open';
CREATE INDEX products_by_name ON products(lower(name));

CREATE VIEW order_totals AS
    SELECT o.id AS order_id, c.name AS customer, o.status, o.created_at,
           sum(i.quantity * i.price_cents) / 100.0 AS total,
           count(*) AS lines
    FROM orders o
    JOIN customers c ON c.id = o.customer_id
    JOIN order_items i ON i.order_id = o.id
    GROUP BY o.id;

CREATE TRIGGER stock_after_sale AFTER INSERT ON order_items BEGIN
    UPDATE products SET stock = stock - NEW.quantity WHERE id = NEW.product_id;
END;

CREATE TRIGGER log_cancel AFTER UPDATE OF status ON orders WHEN NEW.status = 'cancelled' BEGIN
    INSERT INTO audit_log (message) VALUES ('order ' || NEW.id || ' cancelled');
END;

WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 240),
first(k, v) AS (VALUES (0,'Ana'),(1,'Bruno'),(2,'Carla'),(3,'Diego'),(4,'Elisa'),(5,'Felipe'),(6,'Gabi'),(7,'Hugo'),
                       (8,'Iris'),(9,'Joao'),(10,'Kai'),(11,'Lara'),(12,'Miguel'),(13,'Nina'),(14,'Otto'),(15,'Paula')),
last(k, v) AS (VALUES (0,'Silva'),(1,'Souza'),(2,'Costa'),(3,'Lima'),(4,'Rocha'),(5,'Alves'),(6,'Mendes'),(7,'Ito'),
                      (8,'Nakamura'),(9,'Schmidt'),(10,'Rossi'),(11,'Dubois'))
INSERT INTO customers (id, name, email, country, created_at)
SELECT i, f.v || ' ' || l.v,
       lower(f.v || '.' || l.v) || i || '@example.com',
       CASE i % 7 WHEN 0 THEN 'PT' WHEN 1 THEN 'US' WHEN 2 THEN 'DE' WHEN 3 THEN 'JP' ELSE 'BR' END,
       datetime('2024-01-01', '+' || (i * 3) || ' days', '+' || (i * 37 % 1440) || ' minutes')
FROM n JOIN first f ON f.k = i % 16 JOIN last l ON l.k = (i * 7) % 12;

WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 48),
kind(k, v) AS (VALUES (0,'USB-C cable'),(1,'Mechanical keyboard'),(2,'Phone stand'),(3,'Power bank'),(4,'SD card'),
                      (5,'Soldering iron'),(6,'Logic analyzer'),(7,'Dev board'),(8,'OLED display'),(9,'Sensor kit'),
                      (10,'Breadboard'),(11,'Jumper wires'))
INSERT INTO products (id, sku, name, price_cents, stock, thumbnail)
SELECT i, printf('SKU-%04d', i * 13), kind.v || ' ' || char(65 + i / 12) || (i % 12),
       500 + (i * 7919) % 30000, 400 + (i * 31) % 600,
       CASE WHEN i % 4 = 0 THEN randomblob(48) END
FROM n JOIN kind ON kind.k = i % 12;

WITH RECURSIVE n(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM n WHERE i < 1500)
INSERT INTO orders (id, customer_id, created_at, status)
SELECT i, 1 + (i * 97) % 240,
       datetime('2025-01-01', '+' || (abs(random()) % 700) || ' days', '+' || (abs(random()) % 1440) || ' minutes'),
       CASE WHEN i % 23 = 0 THEN 'cancelled' WHEN i % 5 = 0 THEN 'open' WHEN i % 3 = 0 THEN 'paid' ELSE 'shipped' END
FROM n;

WITH RECURSIVE n(i, product, quantity) AS (
    SELECT 1, 1 + abs(random()) % 48, 1 + abs(random()) % 4
    UNION ALL
    SELECT i + 1, 1 + abs(random()) % 48, 1 + abs(random()) % 4 FROM n WHERE i < 4200)
INSERT OR IGNORE INTO order_items (order_id, product_id, quantity, price_cents)
SELECT 1 + (i * 61) % 1500, product, quantity, (SELECT price_cents FROM products WHERE id = product)
FROM n;

UPDATE orders SET status = 'cancelled' WHERE id IN (7, 77, 777);

COMMIT;
ANALYZE;
)SQL";

}  // namespace

bool createSampleDatabase(const std::string& path, std::string& error) {
    std::remove(path.c_str());  // always start from a fresh copy
    sqlite3* db = nullptr;
    if (sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        error = db != nullptr ? sqlite3_errmsg(db) : "cannot create the file";
        sqlite3_close(db);
        return false;
    }
    sqlite3_exec(db, "PRAGMA foreign_keys = ON", nullptr, nullptr, nullptr);
    char* message = nullptr;
    bool ok = sqlite3_exec(db, kSampleSql, nullptr, nullptr, &message) == SQLITE_OK;
    if (!ok) {
        error = message != nullptr ? message : "the sample SQL failed";
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
    }
    sqlite3_free(message);
    sqlite3_close(db);
    return ok;
}

}  // namespace strata
