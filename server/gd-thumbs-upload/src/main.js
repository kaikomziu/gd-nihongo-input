// karuwaka super mod++ のレベルサムネイルを受け付ける Appwrite 関数
//
// MOD から { levelId, image(base64) } を受け取り、いたずらを防ぐために中身を確かめてから
// バケット gd-thumbs に「レベル ID」をファイル ID として保存する。
// - レベル ID は正の整数だけ
// - 画像は JPEG か PNG、5KB〜180KB、横 320〜1000・縦 180〜600、横長（1.5〜2.0 : 1）だけ
// - すでにそのレベルの画像があれば上書きしない（最初に撮った人のものを使う）
// - 同じ IP からは 1 分に 20 枚まで（関数が温まっている間だけの簡易な制限）

const BUCKET = 'gd-thumbs';
const recent = new Map(); // IP -> 時刻の配列

function imageSize(buf) {
  // PNG: 8 バイトの印のあと IHDR に幅と高さ
  if (buf.length > 24 && buf[0] === 0x89 && buf.toString('ascii', 1, 4) === 'PNG') {
    return { type: 'png', w: buf.readUInt32BE(16), h: buf.readUInt32BE(20) };
  }
  // JPEG: SOF マーカーを探す
  if (buf.length > 4 && buf[0] === 0xff && buf[1] === 0xd8) {
    let i = 2;
    while (i + 9 < buf.length) {
      if (buf[i] !== 0xff) { i++; continue; }
      const m = buf[i + 1];
      if ((m >= 0xc0 && m <= 0xc3) || (m >= 0xc5 && m <= 0xc7) || (m >= 0xc9 && m <= 0xcb) || (m >= 0xcd && m <= 0xcf)) {
        return { type: 'jpg', h: buf.readUInt16BE(i + 5), w: buf.readUInt16BE(i + 7) };
      }
      const len = buf.readUInt16BE(i + 2);
      if (len < 2) break;
      i += 2 + len;
    }
  }
  return null;
}

export default async ({ req, res, log, error }) => {
  const endpoint = process.env.APPWRITE_FUNCTION_API_ENDPOINT;
  const project = process.env.APPWRITE_FUNCTION_PROJECT_ID;
  const key = req.headers['x-appwrite-key'];
  const fail = (status, message) => res.json({ ok: false, error: message }, status);

  if (req.method !== 'POST') return fail(405, 'POST only');

  // 簡易な連投の制限
  const ip = String(req.headers['x-forwarded-for'] || 'unknown').split(',')[0].trim();
  const now = Date.now();
  const times = (recent.get(ip) || []).filter((t) => now - t < 60_000);
  if (times.length >= 20) return fail(429, 'too many uploads');
  times.push(now);
  recent.set(ip, times);

  let body;
  try {
    body = typeof req.body === 'string' ? JSON.parse(req.body) : req.body;
  } catch {
    return fail(400, 'bad json');
  }
  const levelId = Number(body?.levelId);
  if (!Number.isInteger(levelId) || levelId <= 0 || levelId > 999999999) return fail(400, 'bad levelId');
  if (typeof body?.image !== 'string') return fail(400, 'no image');

  const buf = Buffer.from(body.image, 'base64');
  if (buf.length < 5 * 1024 || buf.length > 180 * 1024) return fail(400, 'bad size');
  const size = imageSize(buf);
  if (!size) return fail(400, 'not jpeg/png');
  const ratio = size.w / size.h;
  if (size.w < 320 || size.w > 1000 || size.h < 180 || size.h > 600 || ratio < 1.5 || ratio > 2.0) {
    return fail(400, `bad dimensions ${size.w}x${size.h}`);
  }

  const headers = { 'X-Appwrite-Project': project, 'X-Appwrite-Key': key };
  const fileId = String(levelId);

  // すでにあれば上書きしない
  const exists = await fetch(`${endpoint}/storage/buckets/${BUCKET}/files/${fileId}`, { headers });
  if (exists.status === 200) return res.json({ ok: true, existed: true });

  const form = new FormData();
  form.append('fileId', fileId);
  form.append('file', new Blob([buf], { type: size.type === 'png' ? 'image/png' : 'image/jpeg' }), `${fileId}.${size.type}`);
  const up = await fetch(`${endpoint}/storage/buckets/${BUCKET}/files`, { method: 'POST', headers, body: form });
  if (!up.ok) {
    const text = await up.text();
    if (up.status === 409) return res.json({ ok: true, existed: true });
    error(`upload failed ${up.status}: ${text}`);
    return fail(500, 'upload failed');
  }
  log(`saved thumbnail for level ${levelId} (${size.w}x${size.h}, ${buf.length} bytes)`);
  return res.json({ ok: true });
};
