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
    id:    i64,
    name:  String,
    #[serde(default)]
    notes: String,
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
    let sql = format!("SELECT id, name, notes FROM {} ORDER BY id", cat);
    let mut stmt = conn.prepare(&sql).unwrap();
    let items: Vec<FoodItem> = stmt
        .query_map([], |row| {
            Ok(FoodItem {
                id:    row.get(0)?,
                name:  row.get(1)?,
                notes: row.get::<_, Option<String>>(2)?.unwrap_or_default(),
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
    let sql = format!("INSERT INTO {} (name, notes) VALUES (?1,?2)", cat);
    conn.execute(&sql, params![body.name, body.notes]).unwrap();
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
    let sql = format!("UPDATE {} SET name=?1, notes=?2 WHERE id=?3", cat);
    conn.execute(&sql, params![body.name, body.notes, id]).unwrap();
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

fn setup_db(conn: &Connection) {
    conn.execute_batch("
        CREATE TABLE IF NOT EXISTS breakfast  (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS curries    (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS snacks     (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS desserts   (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, notes TEXT);
        CREATE TABLE IF NOT EXISTS condiments (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL);
    ").expect("DB schema init failed");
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
        .route("/api/menu/packed",         get(menu_packed))
        .fallback_service(ServeDir::new(&static_dir))
        .with_state(db);

    let listener = tokio::net::TcpListener::bind("0.0.0.0:9091").await.unwrap();
    println!("Food Manager → http://localhost:9091");
    axum::serve(listener, app).await.unwrap();
}
