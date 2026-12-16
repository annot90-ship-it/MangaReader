import express from 'express';
import type { Request, Response } from 'express';
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';
import { Readable } from 'node:stream';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);

const MODEL_DATA_DIR = process.env.MANGAREADER_DATA_DIR || __dirname;
const PIPER_MODELS_DIR = path.join(MODEL_DATA_DIR, '.piper-models');
const SILERO_MODELS_DIR = path.join(MODEL_DATA_DIR, '.silero-models');
const HF_PIPER_BASE = 'https://huggingface.co/diffusionstudio/piper-voices/resolve/main';
const SILERO_RELEASE_BASE =
  'https://github.com/some1-in-here/silero-tts-onnx/releases/download/v0.5.0';
const SILERO_RAW_DATA_BASE =
  'https://raw.githubusercontent.com/some1-in-here/silero-tts-onnx/master/silero_onnx/data';
// Keep each HTTP response <= 8 MB so reverse proxies (32 MB cap) never reject large ONNX models
const MAX_CHUNK_BYTES = 8 * 1024 * 1024;

const ALLOWED_PIPER_VOICES: Record<string, string> = {
  'ru_RU-dmitri-medium': 'ru/ru_RU/dmitri/medium/ru_RU-dmitri-medium.onnx',
  'ru_RU-ruslan-medium': 'ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx',
  'en_US-lessac-low': 'en/en_US/lessac/low/en_US-lessac-low.onnx',
  'en_US-ryan-low': 'en/en_US/ryan/low/en_US-ryan-low.onnx',
  'zh_CN-huayan-x_low': 'zh/zh_CN/huayan/x_low/zh_CN-huayan-x_low.onnx',
};

const ALLOWED_SILERO_FILES: Record<string, string> = {
  'acoustic_v5_ru.onnx': `${SILERO_RELEASE_BASE}/acoustic_v5_ru.onnx`,
  'vocoder_v5_ru.onnx': `${SILERO_RELEASE_BASE}/vocoder_v5_ru.onnx`,
  'ngram_core.onnx': `${SILERO_RELEASE_BASE}/ngram_core.onnx`,
  'ngrams.json': `${SILERO_RAW_DATA_BASE}/ngrams.json`,
  'exceptions.json': `${SILERO_RAW_DATA_BASE}/exceptions.json`,
};

const inFlightDownloads = new Map<string, Promise<void>>();

async function ensureLocalModelFile(
  filePath: string,
  remoteUrl: string
): Promise<void> {
  if (fs.existsSync(filePath)) return;

  const existing = inFlightDownloads.get(filePath);
  if (existing) {
    await existing;
    return;
  }

  const downloadPromise = (async () => {
    await fsp.mkdir(path.dirname(filePath), { recursive: true });
    const response = await fetch(remoteUrl, { redirect: 'follow' });
    if (!response.ok || !response.body) {
      throw new Error(`Не удалось загрузить локальную модель: HTTP ${response.status}`);
    }

    const tmpPath = `${filePath}.tmp`;
    const fileStream = fs.createWriteStream(tmpPath);
    const bodyStream = Readable.fromWeb(
      response.body as unknown as import('node:stream/web').ReadableStream
    );

    await new Promise<void>((resolve, reject) => {
      bodyStream.pipe(fileStream);
      bodyStream.on('error', reject);
      fileStream.on('finish', resolve);
      fileStream.on('error', reject);
    });

    await fsp.rename(tmpPath, filePath);
  })().finally(() => {
    inFlightDownloads.delete(filePath);
  });

  inFlightDownloads.set(filePath, downloadPromise);
  await downloadPromise;
}

async function startServer() {
  const app = express();
  app.use(express.json({ limit: '1mb' }));

  // Serve local Piper phonemizer WASM/data assets
  app.use(
    '/piper',
    express.static(path.join(__dirname, 'public/piper'), {
      maxAge: '30d',
      setHeaders: (res, filePath) => {
        if (filePath.endsWith('.wasm')) {
          res.setHeader('Content-Type', 'application/wasm');
        } else if (filePath.endsWith('.js')) {
          res.setHeader('Content-Type', 'application/javascript; charset=utf-8');
        }
      },
    })
  );

  // Serve ONNX Runtime Web WASM/ESM assets directly from local node_modules
  app.use(
    '/ort',
    express.static(path.join(__dirname, 'node_modules/onnxruntime-web/dist'), {
      maxAge: '30d',
      setHeaders: (res, filePath) => {
        if (filePath.endsWith('.wasm')) {
          res.setHeader('Content-Type', 'application/wasm');
        } else if (filePath.endsWith('.js')) {
          res.setHeader('Content-Type', 'application/javascript; charset=utf-8');
        }
      },
    })
  );

  // Metadata endpoint returning total size & safe chunk size for proxy-friendly downloads
  app.get('/api/piper-model/:voiceId/meta', async (req: Request, res: Response) => {
    const voiceId = String(req.params.voiceId || '');
    const relPath = ALLOWED_PIPER_VOICES[voiceId];
    if (!relPath) {
      res.status(404).json({ error: 'Запрошенная голосовая модель не поддерживается.' });
      return;
    }

    const localFile = path.join(PIPER_MODELS_DIR, `${voiceId}.onnx`);
    const remoteUrl = `${HF_PIPER_BASE}/${relPath}`;

    try {
      await ensureLocalModelFile(localFile, remoteUrl);
      const stat = await fsp.stat(localFile);
      res.json({
        voiceId,
        totalBytes: stat.size,
        chunkSize: MAX_CHUNK_BYTES,
        chunkCount: Math.ceil(stat.size / MAX_CHUNK_BYTES),
      });
    } catch (err: unknown) {
      const message =
        err instanceof Error ? err.message : 'Ошибка доступа к локальной модели.';
      res.status(502).json({ error: message });
    }
  });

  // Local cached Piper ONNX voice weights endpoint with chunk & Range support (<= 8 MB per response)
  app.get('/api/piper-model/:voiceId/:ext', async (req: Request, res: Response) => {
    const voiceId = String(req.params.voiceId || '');
    const ext = String(req.params.ext || '');
    const relPath = ALLOWED_PIPER_VOICES[voiceId];

    if (!relPath || (ext !== 'onnx' && ext !== 'json')) {
      res.status(404).json({ error: 'Запрошенная голосовая модель не поддерживается.' });
      return;
    }

    const suffix = ext === 'onnx' ? '.onnx' : '.onnx.json';
    const localFile = path.join(PIPER_MODELS_DIR, `${voiceId}${suffix}`);
    const remoteUrl = `${HF_PIPER_BASE}/${ext === 'onnx' ? relPath : `${relPath}.json`}`;

    try {
      await ensureLocalModelFile(localFile, remoteUrl);
      const stat = await fsp.stat(localFile);

      if (ext === 'json') {
        res.setHeader('Content-Length', String(stat.size));
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
        fs.createReadStream(localFile).pipe(res);
        return;
      }

      // Support ?offset=...&length=... chunking for large ONNX files behind 32 MB proxies
      const offsetParam = req.query.offset;
      const lengthParam = req.query.length;
      if (offsetParam !== undefined) {
        const start = Math.max(0, Number(offsetParam) || 0);
        if (start >= stat.size) {
          res.status(416).json({ error: 'Смещение выходит за пределы файла модели.' });
          return;
        }
        const reqLen = Math.min(
          MAX_CHUNK_BYTES,
          Math.max(1, Number(lengthParam) || MAX_CHUNK_BYTES)
        );
        const end = Math.min(stat.size - 1, start + reqLen - 1);
        const chunkBytes = end - start + 1;

        res.setHeader('Content-Length', String(chunkBytes));
        res.setHeader('Content-Type', 'application/octet-stream');
        res.setHeader('X-Total-Bytes', String(stat.size));
        res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
        fs.createReadStream(localFile, { start, end }).pipe(res);
        return;
      }

      // Support HTTP Range header
      const rangeHeader = req.headers.range;
      if (rangeHeader) {
        const match = /bytes=(\d+)-(\d*)/.exec(rangeHeader);
        if (match) {
          const start = Number(match[1]);
          const requestedEnd = match[2] ? Number(match[2]) : start + MAX_CHUNK_BYTES - 1;
          const end = Math.min(stat.size - 1, start + MAX_CHUNK_BYTES - 1, requestedEnd);
          const chunkBytes = end - start + 1;

          res.status(206);
          res.setHeader('Content-Range', `bytes ${start}-${end}/${stat.size}`);
          res.setHeader('Accept-Ranges', 'bytes');
          res.setHeader('Content-Length', String(chunkBytes));
          res.setHeader('Content-Type', 'application/octet-stream');
          fs.createReadStream(localFile, { start, end }).pipe(res);
          return;
        }
      }

      res.setHeader('Accept-Ranges', 'bytes');
      res.setHeader('Content-Length', String(stat.size));
      res.setHeader('Content-Type', 'application/octet-stream');
      res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
      fs.createReadStream(localFile).pipe(res);
    } catch (err: unknown) {
      const message =
        err instanceof Error ? err.message : 'Ошибка доступа к локальной модели.';
      res.status(502).json({ error: message });
    }
  });

  // Metadata endpoint for local Silero v5_ru ONNX & dictionary assets
  app.get('/api/silero-model/:file/meta', async (req: Request, res: Response) => {
    const filename = String(req.params.file || '');
    const remoteUrl = ALLOWED_SILERO_FILES[filename];
    if (!remoteUrl) {
      res.status(404).json({ error: 'Запрошенный файл Silero не найден.' });
      return;
    }

    const localFile = path.join(SILERO_MODELS_DIR, filename);
    try {
      await ensureLocalModelFile(localFile, remoteUrl);
      const stat = await fsp.stat(localFile);
      res.json({
        filename,
        totalBytes: stat.size,
        chunkSize: MAX_CHUNK_BYTES,
        chunkCount: Math.ceil(stat.size / MAX_CHUNK_BYTES),
      });
    } catch (err: unknown) {
      const message =
        err instanceof Error ? err.message : 'Ошибка доступа к локальной модели Silero.';
      res.status(502).json({ error: message });
    }
  });

  // Chunked local Silero v5_ru ONNX / JSON assets endpoint (<= 8 MB per response)
  app.get('/api/silero-model/:file', async (req: Request, res: Response) => {
    const filename = String(req.params.file || '');
    const remoteUrl = ALLOWED_SILERO_FILES[filename];
    if (!remoteUrl) {
      res.status(404).json({ error: 'Запрошенный файл Silero не найден.' });
      return;
    }

    const localFile = path.join(SILERO_MODELS_DIR, filename);
    const isJson = filename.endsWith('.json');

    try {
      await ensureLocalModelFile(localFile, remoteUrl);
      const stat = await fsp.stat(localFile);

      if (isJson) {
        res.setHeader('Content-Length', String(stat.size));
        res.setHeader('Content-Type', 'application/json; charset=utf-8');
        res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
        fs.createReadStream(localFile).pipe(res);
        return;
      }

      const offsetParam = req.query.offset;
      const lengthParam = req.query.length;
      if (offsetParam !== undefined) {
        const start = Math.max(0, Number(offsetParam) || 0);
        if (start >= stat.size) {
          res.status(416).json({ error: 'Смещение выходит за пределы файла Silero.' });
          return;
        }
        const reqLen = Math.min(
          MAX_CHUNK_BYTES,
          Math.max(1, Number(lengthParam) || MAX_CHUNK_BYTES)
        );
        const end = Math.min(stat.size - 1, start + reqLen - 1);
        const chunkBytes = end - start + 1;

        res.setHeader('Content-Length', String(chunkBytes));
        res.setHeader('Content-Type', 'application/octet-stream');
        res.setHeader('X-Total-Bytes', String(stat.size));
        res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
        fs.createReadStream(localFile, { start, end }).pipe(res);
        return;
      }

      const rangeHeader = req.headers.range;
      if (rangeHeader) {
        const match = /bytes=(\d+)-(\d*)/.exec(rangeHeader);
        if (match) {
          const start = Number(match[1]);
          const requestedEnd = match[2] ? Number(match[2]) : start + MAX_CHUNK_BYTES - 1;
          const end = Math.min(stat.size - 1, start + MAX_CHUNK_BYTES - 1, requestedEnd);
          const chunkBytes = end - start + 1;

          res.status(206);
          res.setHeader('Content-Range', `bytes ${start}-${end}/${stat.size}`);
          res.setHeader('Accept-Ranges', 'bytes');
          res.setHeader('Content-Length', String(chunkBytes));
          res.setHeader('Content-Type', 'application/octet-stream');
          fs.createReadStream(localFile, { start, end }).pipe(res);
          return;
        }
      }

      res.setHeader('Accept-Ranges', 'bytes');
      res.setHeader('Content-Length', String(stat.size));
      res.setHeader('Content-Type', 'application/octet-stream');
      res.setHeader('Cache-Control', 'public, max-age=31536000, immutable');
      fs.createReadStream(localFile).pipe(res);
    } catch (err: unknown) {
      const message =
        err instanceof Error ? err.message : 'Ошибка доступа к локальной модели Silero.';
      res.status(502).json({ error: message });
    }
  });

  if (process.env.NODE_ENV !== 'production') {
    const { createServer: createViteServer } = await import('vite');
    const vite = await createViteServer({
      server: { middlewareMode: true },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  } else {
    const distDir = path.join(__dirname, 'dist');
    app.use(express.static(distDir));
    app.get('/{*splat}', (_req: Request, res: Response) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  }

  const port = Number(process.env.PORT) || 3000;
  app.listen(port, '0.0.0.0', () => {
    console.log(`MangaReader Studio server listening on http://0.0.0.0:${port}`);
  });
}

startServer().catch((err) => {
  console.error('Failed to start server:', err);
  process.exit(1);
});
