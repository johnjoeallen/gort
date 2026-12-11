// JDK com.sun.net.httpserver equivalent of gort/http-mid for the routes the benchmark uses: GET / and /health, GET|PUT|DELETE /kv/{key}.
// A ConcurrentHashMap and a LongAdder, one virtual thread per request. usage: java HttpMid --port=18123 (pin the cores with taskset)
import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.LongAdder;

public class HttpMid {
    static final ConcurrentHashMap<String, String> kv = new ConcurrentHashMap<>();
    static final LongAdder writes = new LongAdder();

    static void send(HttpExchange x, int code, String body) throws IOException {
        byte[] b = body.getBytes(StandardCharsets.UTF_8);
        x.getResponseHeaders().set("Content-Type", "text/plain");
        if (code == 204) { x.sendResponseHeaders(204, -1); x.close(); return; }
        x.sendResponseHeaders(code, b.length);
        try (var o = x.getResponseBody()) { o.write(b); }
    }

    public static void main(String[] args) throws Exception {
        int port = 8080;
        for (String a : args) if (a.startsWith("--port=")) port = Integer.parseInt(a.substring(7));
        var s = HttpServer.create(new InetSocketAddress(port), 1024);
        s.createContext("/", x -> {
            try {
                String p = x.getRequestURI().getPath(), m = x.getRequestMethod();
                if (m.equals("GET") && p.equals("/")) send(x, 200, "hello\n");
                else if (m.equals("GET") && p.equals("/health")) send(x, 200, "ok\n");
                else if (p.startsWith("/kv/") && p.length() > 4) {
                    String k = p.substring(4);
                    switch (m) {
                        case "GET" -> { String v = kv.get(k); if (v == null) send(x, 404, "no such key\n"); else send(x, 200, v + "\n"); }
                        case "PUT" -> {
                            String v = new String(x.getRequestBody().readAllBytes(), StandardCharsets.UTF_8);
                            boolean existed = kv.put(k, v) != null; writes.increment();
                            if (existed) send(x, 200, "replaced\n"); else { x.getResponseHeaders().set("Location", "/kv/" + k); send(x, 201, "created\n"); }
                        }
                        case "DELETE" -> { if (kv.remove(k) == null) send(x, 404, "no such key\n"); else { writes.increment(); send(x, 204, ""); } }
                        default -> send(x, 405, "method not allowed\n");
                    }
                } else send(x, 404, "not found\n");
            } catch (IOException e) { x.close(); }
        });
        s.setExecutor(Executors.newVirtualThreadPerTaskExecutor());
        s.start();
    }
}
