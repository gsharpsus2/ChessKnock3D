// Serves the browser build (build/web) to the local network.
// Usage: node serve_web.js [port]   (default port 8080)
// Other devices on the same Wi-Fi/LAN open the printed address in a browser that supports WebGL 2.

const http = require('http');
const fs = require('fs');
const os = require('os');
const path = require('path');

const root = path.resolve(__dirname, 'build', 'web');
const port = Number(process.argv[2]) || 8080;

const mimeTypes = {
    '.html': 'text/html; charset=utf-8',
    '.js': 'text/javascript; charset=utf-8',
    '.wasm': 'application/wasm',
    '.json': 'application/json; charset=utf-8',
    '.data': 'application/octet-stream',
    '.css': 'text/css; charset=utf-8',
    '.png': 'image/png',
    '.svg': 'image/svg+xml',
    '.ico': 'image/x-icon',
};

const server = http.createServer((req, res) => {
    let urlPath;
    try {
        urlPath = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
    } catch {
        res.writeHead(400);
        return res.end('Bad request');
    }
    if (urlPath === '/' || urlPath.endsWith('/')) urlPath += 'chess3d.html';

    const file = path.normalize(path.join(root, urlPath));
    if (file !== root && !file.startsWith(root + path.sep)) {
        res.writeHead(403);
        return res.end('Forbidden');
    }

    fs.readFile(file, (err, data) => {
        if (err) {
            res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
            return res.end('Not found');
        }
        res.writeHead(200, {
            'Content-Type': mimeTypes[path.extname(file).toLowerCase()] || 'application/octet-stream',
            'Cache-Control': 'no-cache',
        });
        res.end(data);
    });
});

server.listen(port, '0.0.0.0', () => {
    console.log(`Serving ${root}`);
    console.log(`On this computer: http://localhost:${port}/`);
    for (const list of Object.values(os.networkInterfaces())) {
        for (const addr of list || []) {
            if (addr.family === 'IPv4' && !addr.internal) {
                console.log(`On the local network: http://${addr.address}:${port}/`);
            }
        }
    }
});
