#!/usr/bin/env node
// 用 Khronos glTF-Validator 校验 glTF/GLB，外部资源从本地磁盘读取
const fs = require('fs');
const path = require('path');
const validator = require('gltf-validator');

async function validate(file) {
  const dir = path.dirname(file);
  const data = fs.readFileSync(file);
  const report = await validator.validateBytes(new Uint8Array(data), {
    uri: path.basename(file),
    externalResourceFunction: (uri) => {
      const p = path.join(dir, decodeURIComponent(uri));
      if (!fs.existsSync(p)) {
        return Promise.reject(new Error('missing: ' + uri));
      }
      return Promise.resolve(new Uint8Array(fs.readFileSync(p)));
    },
  });
  const i = report.issues;
  console.log(`${path.basename(path.dirname(file))}/${path.basename(file)}`);
  console.log(`  errors=${i.numErrors} warnings=${i.numWarnings} infos=${i.numInfos} hints=${i.numHints}`);
  if (i.numErrors || i.numWarnings) {
    for (const m of i.messages.filter((m) => m.severity <= 1).slice(0, 8)) {
      console.log(`  [${m.severity === 0 ? 'ERR' : 'WARN'}] ${m.code} ${m.pointer || ''} ${m.message}`);
    }
  }
  const info = report.info || {};
  console.log(`  drawCalls=${info.drawCallCount} tris=${info.totalTriangleCount} verts=${info.totalVertexCount} materials=${info.materialCount} anims=${info.animationCount} maxInfluence=${info.maxInfluences}`);
  return report;
}

(async () => {
  for (const f of process.argv.slice(2)) {
    try {
      await validate(f);
    } catch (e) {
      console.log(`${f}: FAILED ${e.message}`);
    }
  }
})();
