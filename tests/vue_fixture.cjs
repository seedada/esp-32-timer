const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { resolve } = require('node:path');
const web = require('node:module').createRequire(require.resolve('../web/package.json'));
const { parse, compileScript } = web('vue/compiler-sfc');
const ts = web('typescript');
const { createRenderer, h, reactive, nextTick } = web('vue');

/**
 * file 相对 web/src，例如 compile('utils/trend.ts')。只加载 imports 显式提供的依赖，避免误连设备。
 * globals 仅对当前模块生效，便于替换时钟和下载接口而不影响其他用例。
 */
function compile(file, imports = {}, globals = {}) {
  const filename = resolve(__dirname, '../web/src', file);
  let source = readFileSync(filename, 'utf8');
  if (file.endsWith('.vue')) {
    const { descriptor, errors } = parse(source, { filename });
    assert.deepEqual(errors, []);
    source = compileScript(descriptor, {
      id: 'test', inlineTemplate: true,
      // 让表头等静态片段也走节点渲染，无需浏览器解析 HTML 字符串。
      templateOptions: { compilerOptions: { hoistStatic: false } },
    }).content;
  }
  const compilerOptions = { target: ts.ScriptTarget.ES2022, module: ts.ModuleKind.CommonJS };
  const code = ts.transpileModule(source, { compilerOptions }).outputText;
  const exports = {};
  const load = new Function('exports', 'require', ...Object.keys(globals), code);
  load(exports, name => {
    if (name === 'vue') return web(name);
    assert.ok(Object.hasOwn(imports, name), `未模拟的依赖：${name}`);
    return imports[name];
  }, ...Object.values(globals));
  return exports;
}

// 仅保留模板实际插入的节点，避免把 v-if 已移除的旧记录误判为刷新后仍然可见。
const node = (tag, text = '') => ({ tag, text, props: {}, children: [] });
function remove(child) {
  if (child.parent) child.parent.children.splice(child.parent.children.indexOf(child), 1);
  child.parent = null;
}
const renderer = createRenderer({
  createElement: tag => node(tag),
  createText: text => node('#text', text),
  createComment: () => node('#comment'),
  patchProp(el, key, prev, next) { el.props[key] = next; },
  setText(el, text) { el.text = text; },
  setElementText(el, text) { el.text = text; el.children = []; },
  parentNode: el => el.parent,
  nextSibling(el) {
    const siblings = el.parent.children;
    return siblings[siblings.indexOf(el) + 1] || null;
  },
  remove,
  insert(child, parent, anchor) {
    remove(child);
    child.parent = parent;
    const siblings = parent.children;
    siblings.splice(anchor ? siblings.indexOf(anchor) : siblings.length, 0, child);
  },
});
const text = el => el.text + el.children.map(text).join('');
const nodes = el => [el, ...el.children.flatMap(nodes)];
const flush = () => new Promise(resolve => setImmediate(resolve));

/** 例：mount('views/DeviceView', props, imports)。在父组件渲染时读取 props，轮询修改才会传到子组件。 */
function mount(file, props, imports, globals) {
  const component = compile(`components/${file}.vue`, imports, globals).default;
  const root = node('root');
  const app = renderer.createApp(() => h(component, { ...props }));
  app.mount(root);
  return { app, root, text: () => text(root), find: tag => nodes(root).find(el => el.tag === tag) };
}

module.exports = { compile, mount, text, nodes, flush, reactive, nextTick };
