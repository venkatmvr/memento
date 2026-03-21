use axum::{
    extract::{Path, State},
    http::{header, StatusCode},
    response::IntoResponse,
    routing::{delete, get, put},
    Json, Router,
};
use rusqlite::{params, Connection};
use serde::{Deserialize, Serialize};
use std::sync::{Arc, Mutex};
use tower_http::services::ServeDir;

type Db = Arc<Mutex<Connection>>;

#[derive(Debug, Serialize, Deserialize)]
struct FoodItem {
    #[serde(default)]
    id:         i64,
    name:       String,
    #[serde(default)]
    notes:      String,
    #[serde(default)]
    ingredient: String,
}

#[derive(Debug, Serialize, Deserialize)]
struct Condiment {
    #[serde(default)]
    id:   i64,
    name: String,
}

#[derive(Debug, Deserialize)]
struct FoodInput {
    name:  String,
    #[serde(default)]
    notes: String,
    #[serde(default)]
    ingredient: String,
}

fn valid_category(cat: &str) -> bool {
    matches!(cat, "breakfast" | "curries" | "snacks" | "desserts")
}

// GET /api/foods/:category
async fn list_foods(Path(cat): Path<String>, State(db): State<Db>) -> impl IntoResponse {
    if !valid_category(&cat) {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "invalid category"}))).into_response();
    }
    let conn = db.lock().unwrap();
    let sql = format!("SELECT id, name, notes, ingredient FROM {} ORDER BY id", cat);
    let mut stmt = conn.prepare(&sql).unwrap();
    let items: Vec<FoodItem> = stmt
        .query_map([], |row| {
            Ok(FoodItem {
                id:         row.get(0)?,
                name:       row.get(1)?,
                notes:      row.get::<_, Option<String>>(2)?.unwrap_or_default(),
                ingredient: row.get::<_, Option<String>>(3)?.unwrap_or_default(),
            })
        })
        .unwrap()
        .filter_map(|r| r.ok())
        .collect();
    Json(items).into_response()
}

// POST /api/foods/:category
async fn add_food(
    Path(cat): Path<String>,
    State(db): State<Db>,
    Json(body): Json<FoodInput>,
) -> impl IntoResponse {
    if !valid_category(&cat) {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "invalid category"}))).into_response();
    }
    if body.name.is_empty() || body.name.len() > 18 {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "name must be 1-18 chars"}))).into_response();
    }
    let conn = db.lock().unwrap();
    let sql = format!("INSERT INTO {} (name, notes, ingredient) VALUES (?1,?2,?3)", cat);
    conn.execute(&sql, params![body.name, body.notes, body.ingredient]).unwrap();
    let id = conn.last_insert_rowid();
    Json(serde_json::json!({"id": id})).into_response()
}

// PUT /api/foods/:category/:id
async fn update_food(
    Path((cat, id)): Path<(String, i64)>,
    State(db): State<Db>,
    Json(body): Json<FoodInput>,
) -> impl IntoResponse {
    if !valid_category(&cat) {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "invalid category"}))).into_response();
    }
    if body.name.is_empty() || body.name.len() > 18 {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "name must be 1-18 chars"}))).into_response();
    }
    let conn = db.lock().unwrap();
    let sql = format!("UPDATE {} SET name=?1, notes=?2, ingredient=?3 WHERE id=?4", cat);
    conn.execute(&sql, params![body.name, body.notes, body.ingredient, id]).unwrap();
    Json(serde_json::json!({"ok": true})).into_response()
}

// DELETE /api/foods/:category/:id
async fn delete_food(
    Path((cat, id)): Path<(String, i64)>,
    State(db): State<Db>,
) -> impl IntoResponse {
    if !valid_category(&cat) {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "invalid category"}))).into_response();
    }
    let conn = db.lock().unwrap();
    let sql = format!("DELETE FROM {} WHERE id=?1", cat);
    conn.execute(&sql, params![id]).unwrap();
    Json(serde_json::json!({"ok": true})).into_response()
}

// GET /api/ingredients
async fn list_ingredients(State(db): State<Db>) -> impl IntoResponse {
    let conn = db.lock().unwrap();
    let mut stmt = conn.prepare("SELECT id, name FROM ingredients ORDER BY name").unwrap();
    let items: Vec<serde_json::Value> = stmt
        .query_map([], |row| Ok((row.get::<_, i64>(0)?, row.get::<_, String>(1)?)))
        .unwrap()
        .filter_map(|r| r.ok())
        .map(|(id, name)| serde_json::json!({"id": id, "name": name}))
        .collect();
    Json(items).into_response()
}

// POST /api/ingredients
async fn add_ingredient(State(db): State<Db>, Json(body): Json<serde_json::Value>) -> impl IntoResponse {
    let name = body["name"].as_str().unwrap_or("").trim().to_string();
    if name.is_empty() {
        return (StatusCode::BAD_REQUEST, Json(serde_json::json!({"error": "name required"}))).into_response();
    }
    let conn = db.lock().unwrap();
    match conn.execute("INSERT INTO ingredients (name) VALUES (?1)", params![name]) {
        Ok(_) => Json(serde_json::json!({"id": conn.last_insert_rowid()})).into_response(),
        Err(_) => (StatusCode::CONFLICT, Json(serde_json::json!({"error": "already exists"}))).into_response(),
    }
}

// DELETE /api/ingredients/:id
async fn delete_ingredient(Path(id): Path<i64>, State(db): State<Db>) -> impl IntoResponse {
    let conn = db.lock().unwrap();
    conn.execute("DELETE FROM ingredients WHERE id=?1", params![id]).unwrap();
    Json(serde_json::json!({"ok": true})).into_response()
}

// GET /api/condiments
async fn list_condiments(State(db): State<Db>) -> impl IntoResponse {
    let conn = db.lock().unwrap();
    let mut stmt = conn.prepare("SELECT id, name FROM condiments ORDER BY id").unwrap();
    let items: Vec<Condiment> = stmt
        .query_map([], |row| Ok(Condiment { id: row.get(0)?, name: row.get(1)? }))
        .unwrap()
        .filter_map(|r| r.ok())
        .collect();
    Json(items).into_response()
}

// POST /api/condiments
async fn add_condiment(State(db): State<Db>, Json(body): Json<serde_json::Value>) -> impl IntoResponse {
    let name = body["name"].as_str().unwrap_or("").to_string();
    let conn = db.lock().unwrap();
    conn.execute("INSERT INTO condiments (name) VALUES (?1)", params![name]).unwrap();
    let id = conn.last_insert_rowid();
    Json(serde_json::json!({"id": id})).into_response()
}

// DELETE /api/condiments/:id
async fn delete_condiment(Path(id): Path<i64>, State(db): State<Db>) -> impl IntoResponse {
    let conn = db.lock().unwrap();
    conn.execute("DELETE FROM condiments WHERE id=?1", params![id]).unwrap();
    Json(serde_json::json!({"ok": true})).into_response()
}

// GET /api/menu/packed — called by Pico W firmware
async fn menu_packed(State(db): State<Db>) -> impl IntoResponse {
    println!("[→] GET /api/menu/packed");
    let conn = db.lock().unwrap();
    let categories = ["BREAKFAST", "CURRIES", "SNACKS", "DESSERTS"];
    let tables     = ["breakfast", "curries", "snacks", "desserts"];
    let mut out = String::new();
    for (cat, tbl) in categories.iter().zip(tables.iter()) {
        out.push_str(cat);
        out.push('\n');
        let sql = format!("SELECT name FROM {} ORDER BY id", tbl);
        if let Ok(mut stmt) = conn.prepare(&sql) {
            let names: Vec<String> = stmt
                .query_map([], |row| row.get(0))
                .unwrap()
                .filter_map(|r| r.ok())
                .collect();
            for name in names {
                out.push_str(&name);
                out.push('\n');
            }
        }
        out.push_str("|\n");
    }
    out.push_str("---END---\n");
    println!("[←] {} bytes", out.len());
    (StatusCode::OK, [(header::CONTENT_TYPE, "text/plain")], out)
}

// GET /api/browse/packed — ingredient browser for Pico W firmware
// Format:
//   INGREDIENTS\n<name>\n...\n|\n
//   <ingredient>\nBREAKFAST\n<food>\n...\n|\nCURRIES\n...\n|\nSNACKS\n...\n|\nDESSERTS\n...\n|\n~\n
//   ---END---\n
async fn browse_packed(State(db): State<Db>) -> impl IntoResponse {
    println!("[→] GET /api/browse/packed");
    let conn = db.lock().unwrap();
    let tables = ["breakfast", "curries", "snacks", "desserts"];

    // Collect distinct ingredients (non-null, non-empty) across all tables
    let mut ingredients: Vec<String> = Vec::new();
    for tbl in &tables {
        let sql = format!(
            "SELECT DISTINCT ingredient FROM {} WHERE ingredient IS NOT NULL AND ingredient != '' ORDER BY ingredient",
            tbl
        );
        if let Ok(mut stmt) = conn.prepare(&sql) {
            let names: Vec<String> = stmt
                .query_map([], |row| row.get(0))
                .unwrap()
                .filter_map(|r| r.ok())
                .collect();
            for name in names {
                if !ingredients.contains(&name) {
                    ingredients.push(name);
                }
            }
        }
    }
    ingredients.sort();

    let mut out = String::new();

    // Header block: list of all ingredient names
    out.push_str("INGREDIENTS\n");
    for ing in &ingredients {
        out.push_str(ing);
        out.push('\n');
    }
    out.push_str("|\n");

    // One block per ingredient
    let cat_labels = ["BREAKFAST", "CURRIES", "SNACKS", "DESSERTS"];
    for ing in &ingredients {
        out.push_str(ing);
        out.push('\n');
        for (tbl, label) in tables.iter().zip(cat_labels.iter()) {
            out.push_str(label);
            out.push('\n');
            let sql = format!(
                "SELECT name FROM {} WHERE ingredient=?1 ORDER BY id",
                tbl
            );
            if let Ok(mut stmt) = conn.prepare(&sql) {
                let names: Vec<String> = stmt
                    .query_map(params![ing], |row| row.get(0))
                    .unwrap()
                    .filter_map(|r| r.ok())
                    .collect();
                for name in names {
                    out.push_str(&name);
                    out.push('\n');
                }
            }
            out.push_str("|\n");
        }
        out.push_str("~\n");
    }
    out.push_str("---END---\n");
    println!("[←] browse {} bytes", out.len());
    (StatusCode::OK, [(header::CONTENT_TYPE, "text/plain")], out)
}

fn setup_db(conn: &Connection) {
    conn.execute_batch("
        CREATE TABLE IF NOT EXISTS breakfast  (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS curries    (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS snacks     (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS desserts   (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS condiments   (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL);
        CREATE TABLE IF NOT EXISTS ingredients  (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE);
    ").expect("DB schema init failed");

    // Migrate: add ingredient column if not already present
    for tbl in &["breakfast", "curries", "snacks", "desserts"] {
        let sql = format!("ALTER TABLE {} ADD COLUMN ingredient TEXT", tbl);
        let _ = conn.execute_batch(&sql); // ignore error if column already exists
    }
}

#[tokio::main]
async fn main() {
    let manifest = env!("CARGO_MANIFEST_DIR");
    let db_path    = format!("{}/../data/food.db", manifest);
    let static_dir = format!("{}/src/static",      manifest);

    let conn = Connection::open(&db_path).expect("Cannot open data/food.db");
    setup_db(&conn);
    let db: Db = Arc::new(Mutex::new(conn));

    let app = Router::new()
        .route("/health",                  get(|| async { "OK" }))
        .route("/api/foods/:category",     get(list_foods).post(add_food))
        .route("/api/foods/:category/:id", put(update_food).delete(delete_food))
        .route("/api/condiments",          get(list_condiments).post(add_condiment))
        .route("/api/condiments/:id",      delete(delete_condiment))
        .route("/api/ingredients",          get(list_ingredients).post(add_ingredient))
        .route("/api/ingredients/:id",     delete(delete_ingredient))
        .route("/api/menu/packed",         get(menu_packed))
        .route("/api/browse/packed",       get(browse_packed))
        .fallback_service(ServeDir::new(&static_dir))
        .with_state(db);

    let listener = tokio::net::TcpListener::bind("0.0.0.0:9091").await.unwrap();
    println!("Food Manager → http://localhost:9091");
    axum::serve(listener, app).await.unwrap();
}
