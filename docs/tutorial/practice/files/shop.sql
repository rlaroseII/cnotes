-- The practice shop's database, for the tutorial's databases lessons.
-- cnotes makes files/shop.db from it with sqlite3 when a lesson starts.
PRAGMA foreign_keys = ON;
CREATE TABLE customers (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    city TEXT,
    email TEXT
);
CREATE TABLE products (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    price REAL NOT NULL
);
CREATE TABLE orders (
    id INTEGER PRIMARY KEY,
    customer_id INTEGER NOT NULL REFERENCES customers(id),
    placed TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'open'
);
CREATE TABLE order_items (
    order_id INTEGER NOT NULL REFERENCES orders(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    quantity INTEGER NOT NULL,
    PRIMARY KEY (order_id, product_id)
);
INSERT INTO customers VALUES
    (1, 'Ann Lee', 'Chicago', 'ann@example.com'),
    (2, 'Bo Park', 'Madison', 'bo@example.com'),
    (3, 'Cy Diaz', 'Chicago', 'cy@example.com');
INSERT INTO products VALUES
    (1, 'Toner, black', 89.50),
    (2, 'Paper, 5 reams', 34.00),
    (3, 'Label tape', 12.25);
INSERT INTO orders VALUES
    (101, 1, '2026-11-28', 'shipped'),
    (102, 2, '2026-12-01', 'open'),
    (103, 1, '2026-12-02', 'open');
INSERT INTO order_items VALUES
    (101, 1, 2), (101, 2, 1), (102, 3, 4), (103, 2, 2);
