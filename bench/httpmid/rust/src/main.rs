// hyper + Tokio equivalent of gort/http-mid for the routes the benchmark uses: GET / and /health, GET|PUT|DELETE /kv/{key}.
// A std RwLock'd HashMap and a write counter, as store.gort has. usage: httpmid_rs port=18122 workers=4
use bytes::Bytes;
use http_body_util::{BodyExt, Full};
use hyper::{body::Incoming, server::conn::http1, service::service_fn, Method, Request, Response, StatusCode};
use hyper_util::rt::TokioIo;
use std::collections::HashMap;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, RwLock};
use tokio::net::TcpListener;

struct Store { kv: RwLock<HashMap<String, String>>, writes: AtomicU64 }

fn text(code: u16, body: impl Into<Bytes>) -> Response<Full<Bytes>> {
    Response::builder().status(code).header("content-type", "text/plain").body(Full::new(body.into())).unwrap()
}

async fn handle(req: Request<Incoming>, s: Arc<Store>) -> Result<Response<Full<Bytes>>, std::convert::Infallible> {
    let path = req.uri().path().to_string();
    let m = req.method().clone();
    Ok(match (&m, path.as_str()) {
        (&Method::GET, "/") => text(200, "hello\n"),
        (&Method::GET, "/health") => text(200, "ok\n"),
        (_, p) if p.starts_with("/kv/") && p.len() > 4 => {
            let key = p[4..].to_string();
            match m {
                Method::GET => match s.kv.read().unwrap().get(&key) {
                    Some(v) => text(200, format!("{v}\n")),
                    None => text(404, "no such key\n"),
                },
                Method::PUT => {
                    let body = req.into_body().collect().await.map(|b| b.to_bytes()).unwrap_or_default();
                    let existed = s.kv.write().unwrap().insert(key.clone(), String::from_utf8_lossy(&body).into_owned()).is_some();
                    s.writes.fetch_add(1, Ordering::Relaxed);
                    if existed { text(200, "replaced\n") } else {
                        let mut r = text(201, "created\n");
                        r.headers_mut().insert("location", format!("/kv/{key}").parse().unwrap());
                        r
                    }
                }
                Method::DELETE => {
                    if s.kv.write().unwrap().remove(&key).is_some() { s.writes.fetch_add(1, Ordering::Relaxed); Response::builder().status(StatusCode::NO_CONTENT).body(Full::new(Bytes::new())).unwrap() } else { text(404, "no such key\n") }
                }
                _ => text(405, "method not allowed\n"),
            }
        }
        _ => text(404, "not found\n"),
    })
}

fn main() {
    let (mut port, mut workers) = (8080u16, 1usize);
    for a in std::env::args().skip(1) {
        if let Some(v) = a.strip_prefix("port=") { port = v.parse().unwrap() }
        if let Some(v) = a.strip_prefix("workers=") { workers = v.parse().unwrap() }
    }
    let s = Arc::new(Store { kv: RwLock::new(HashMap::new()), writes: AtomicU64::new(0) });
    let rt = tokio::runtime::Builder::new_multi_thread().worker_threads(workers).enable_all().build().unwrap();
    rt.block_on(async move {
        let l = TcpListener::bind(("0.0.0.0", port)).await.unwrap();
        loop {
            let (sock, _) = l.accept().await.unwrap();
            sock.set_nodelay(true).ok();
            let s = s.clone();
            tokio::spawn(async move {
                let _ = http1::Builder::new().serve_connection(TokioIo::new(sock), service_fn(move |r| handle(r, s.clone()))).await;
            });
        }
    });
}
