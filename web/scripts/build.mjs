import { mkdir, readFile, writeFile } from 'node:fs/promises';

const [html, css, js] = await Promise.all([
  readFile(new URL('../dist/index.html', import.meta.url), 'utf8'),
  readFile(new URL('../dist/styles.css', import.meta.url), 'utf8'),
  readFile(new URL('../dist/app.js', import.meta.url), 'utf8'),
]);

const worker = `
const assets = {
  '/': { type: 'text/html; charset=utf-8', body: ${JSON.stringify(html)} },
  '/index.html': { type: 'text/html; charset=utf-8', body: ${JSON.stringify(html)} },
  '/styles.css': { type: 'text/css; charset=utf-8', body: ${JSON.stringify(css)} },
  '/app.js': { type: 'text/javascript; charset=utf-8', body: ${JSON.stringify(js)} },
};

const DEVICE_CODE = 'BIBI-7K2P9';
const IMAGE_BYTES = 466 * 466 * 2;

function json(data, status = 200) {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      'content-type': 'application/json; charset=utf-8',
      'cache-control': 'no-store',
    },
  });
}

async function handleApi(request, url, env) {
  const basePath = '/app-api/devices/' + DEVICE_CODE;
  const isUpload = request.method === 'POST' && url.pathname === basePath + '/photo';
  const isStatus = request.method === 'GET' && url.pathname === basePath + '/status';
  if (!isUpload && !isStatus) return json({ error: 'not_found' }, 404);
  if (!env.BIBI_API_ORIGIN || !env.BIBI_UPLOAD_KEY) {
    return json({ error: 'api_not_configured' }, 503);
  }

  let image;
  if (isUpload) {
    if (request.headers.get('Origin') !== url.origin) return json({ error: 'invalid_origin' }, 403);
    if (request.headers.get('Content-Type') !== 'application/x-bibi-rgb565') {
      return json({ error: 'unsupported_image_format' }, 415);
    }
    if (Number(request.headers.get('Content-Length')) !== IMAGE_BYTES) {
      return json({ error: 'invalid_image_size' }, 400);
    }
    image = await request.arrayBuffer();
    if (image.byteLength !== IMAGE_BYTES) return json({ error: 'invalid_image_size' }, 400);
  }

  try {
    const apiPath = url.pathname.replace(/^\\/app-api\\//, '/api/');
    const upstream = await fetch(new URL(apiPath, env.BIBI_API_ORIGIN), {
      method: request.method,
      headers: {
        'Content-Type': 'application/x-bibi-rgb565',
        'X-BIBI-Upload-Key': env.BIBI_UPLOAD_KEY,
      },
      redirect: 'error',
      body: image,
    });
    const payload = await upstream.json();
    if (isStatus && payload.hasPhoto) payload.bytes = IMAGE_BYTES;
    return json(payload, upstream.status);
  } catch {
    return json({ error: 'device_api_unreachable' }, 502);
  }
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname.startsWith('/app-api/')) return handleApi(request, url, env);
    const asset = assets[url.pathname];
    if (!asset) return new Response('Not found', { status: 404 });
    return new Response(asset.body, {
      headers: {
        'content-type': asset.type,
        'cache-control': asset.type.startsWith('text/html') ? 'no-cache' : 'public, max-age=300',
      },
    });
  },
};
`;

await mkdir(new URL('../dist/server/', import.meta.url), { recursive: true });
await writeFile(new URL('../dist/server/index.js', import.meta.url), worker);
