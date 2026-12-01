/**
 * SmartPlant 前端 本地服务器（Node 版，Python 找不到时用）
 *
 * 和 serve.py 一样，重点是把 .js 的 MIME 钉成 text/javascript ——
 * 浏览器对 ES module 强制做 MIME 检查，发成 text/plain 就拒绝执行，
 * 表现就是 3D 一直"加载中"。Windows 注册表把 .js 记成 text/plain，
 * Python 的 http.server 会照办，所以两个版本都自己写死 MIME。
 *
 * 用法： node serve.js [端口]     默认 5173
 */
const http = require('http');
const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');

const PORT = Number(process.argv[2]) || 5173;
const ROOT = __dirname;

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.jpeg': 'image/jpeg',
  '.gif': 'image/gif',
  '.ico': 'image/x-icon',
  '.glb': 'model/gltf-binary',
  '.gltf': 'model/gltf+json',
};

const server = http.createServer((req, res) => {
  let pathname;
  try {
    pathname = decodeURIComponent(new URL(req.url, 'http://localhost').pathname);
  } catch (e) {
    res.writeHead(400);
    return res.end('bad request');
  }
  if (pathname === '/') pathname = '/index.html';

  const file = path.join(ROOT, pathname);
  if (!file.startsWith(ROOT)) {
    res.writeHead(403);
    return res.end('forbidden');
  }

  fs.readFile(file, (err, buf) => {
    if (err) {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('404 ' + pathname);
      console.log('  404 ' + pathname);
      return;
    }
    const ext = path.extname(file).toLowerCase();
    res.writeHead(200, {
      'Content-Type': MIME[ext] || 'application/octet-stream',
      'Cache-Control': 'no-store, max-age=0',
    });
    res.end(buf);
    console.log('  200 ' + pathname);
  });
});

server.on('error', (e) => {
  if (e.code === 'EADDRINUSE') {
    console.error('');
    console.error('  Port ' + PORT + ' is already in use.');
    console.error('  Close the other server window, or run:  node serve.js 5174');
    console.error('');
  } else {
    console.error('  ' + e.message);
  }
  process.exit(1);
});

server.listen(PORT, () => {
  const url = 'http://localhost:' + PORT;
  console.log('='.repeat(56));
  console.log('  SmartPlant web  ->  ' + url);
  console.log('  Keep this window open. Close it to stop the server.');
  console.log('='.repeat(56));
  try {
    const p = spawn('cmd', ['/c', 'start', '', url], { detached: true, stdio: 'ignore' });
    p.unref();
  } catch (e) {
    /* 打不开就算了，用户自己开浏览器 */
  }
});
