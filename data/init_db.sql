-- South Indian Food Database Schema + Seed Data
-- Run once: sqlite3 food.db < tools/init_db.sql

CREATE TABLE IF NOT EXISTS breakfast (
    id    INTEGER PRIMARY KEY AUTOINCREMENT,
    name  TEXT NOT NULL,
    notes TEXT
);

CREATE TABLE IF NOT EXISTS curries (
    id    INTEGER PRIMARY KEY AUTOINCREMENT,
    name  TEXT NOT NULL,
    notes TEXT
);

CREATE TABLE IF NOT EXISTS snacks (
    id    INTEGER PRIMARY KEY AUTOINCREMENT,
    name  TEXT NOT NULL,
    notes TEXT
);

CREATE TABLE IF NOT EXISTS desserts (
    id    INTEGER PRIMARY KEY AUTOINCREMENT,
    name  TEXT NOT NULL,
    notes TEXT
);

CREATE TABLE IF NOT EXISTS condiments (
    id   INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL
);

-- Breakfast
INSERT INTO breakfast (name, notes) VALUES
  ('Idli',           'Soft fluffy rice-lentil cakes'),
  ('Dosa',           'Thin crispy fermented rice-lentil crepe'),
  ('Pesarattu',      'Green moong dal dosa'),
  ('Upma',           'Semolina cooked with veggies'),
  ('Ven Pongal',     'Rice and moong dal with pepper and ghee'),
  ('Punugulu',       'Crispy idli-batter balls'),
  ('Medu Vada',      'Deep-fried urad dal doughnuts'),
  ('Dibba Roti',     'Thick urad dal rice pancake'),
  ('Pesarattu Upma', 'Pesarattu stuffed with upma'),
  ('Sarva Pindi',    'Spicy rice flour pancake with peanuts'),
  ('Bobbatlu',       'Sweet stuffed paratha');

-- Curries
INSERT INTO curries (name, notes) VALUES
  ('Gutti Vankaya',    'Stuffed baby brinjal in peanut-sesame gravy'),
  ('Bendakaya Pulusu', 'Okra in tamarind gravy'),
  ('Tomato Pappu',     'Tomato lentil dal'),
  ('Gongura Pappu',    'Sorrel leaves lentil dal'),
  ('Majjiga Pulusu',   'Buttermilk stew with veggies'),
  ('Dosakaya Pulusu',  'Cucumber in tamarind gravy'),
  ('Kodi Kura',        'Spicy Andhra chicken curry'),
  ('Natu Kodi Pulusu', 'Country chicken in tamarind gravy'),
  ('Gongura Mamsam',   'Gongura mutton or chicken'),
  ('Chepala Pulusu',   'Fish in tamarind gravy'),
  ('Mutton Kura',      'Spicy mutton gravy'),
  ('Bagara Baingan',   'Eggplant in sesame-peanut gravy');

-- Snacks
INSERT INTO snacks (name, notes) VALUES
  ('Punugulu',    'Crispy idli-batter deep-fried balls'),
  ('Mirchi Bajji','Stuffed green chillies in besan batter'),
  ('Masala Vada', 'Spicy urad dal vada'),
  ('Vankaya Bajji','Brinjal dipped in besan batter'),
  ('Chakodi',     'Rice flour spiral snack'),
  ('Palakayalu',  'Tiny crunchy rice flour balls'),
  ('Murukku',     'Spicy rice flour murukku'),
  ('Boondi Mix',  'Spiced boondi with peanuts and sev'),
  ('Sarva Pindi', 'Rice flour pancake with chana dal'),
  ('Uggani',      'Puffed rice with onions and tomatoes');

-- Desserts
INSERT INTO desserts (name, notes) VALUES
  ('Pootharekulu',    'Rice paper with ghee and sugar'),
  ('Ariselu',         'Deep-fried rice flour jaggery discs'),
  ('Sunnundalu',      'Roasted urad dal laddu'),
  ('Bobbatlu',        'Chana dal-jaggery stuffed paratha'),
  ('Kakinada Kaja',   'Crispy layered fried dough in syrup'),
  ('Bandar Laddu',    'Besan laddu with jaggery and cashews'),
  ('Palakova',        'Reduced milk sweetened with sugar'),
  ('Kajjikayalu',     'Fried pastries stuffed with coconut'),
  ('Gavvalu',         'Rice shells in jaggery syrup'),
  ('Qubani Meetha',   'Stewed dried apricots with cream'),
  ('Double ka Meetha','Fried bread in sweetened milk'),
  ('Boorelu',         'Chana dal-jaggery stuffed fried balls'),
  ('Rava Laddu',      'Roasted semolina with ghee and nuts');

-- Condiments
INSERT INTO condiments (name) VALUES
  ('Rasam'),
  ('Sambar'),
  ('Coconut Chutney'),
  ('Ginger Chutney'),
  ('Tamarind Chutney'),
  ('Yogurt');
