const state = {
  page: 1,
  pageSize: 6,
  total: 0,
  token: localStorage.getItem('oe_token') || '',
  user: localStorage.getItem('oe_user') || ''
};

const CAT_LABELS = {
  announcement: '官方公告',
  database: '数据库',
  storage: '对象存储',
  architecture: '架构设计',
  general: '综合讨论'
};

function showToast(msg) {
  const el = document.getElementById('toast');
  el.textContent = msg;
  el.classList.remove('hidden');
  setTimeout(() => el.classList.add('hidden'), 2800);
}

function openModal(id) { document.getElementById(id).classList.remove('hidden'); }
function closeModal(id) { document.getElementById(id).classList.add('hidden'); }

function updateAuthUI() {
  const btn = document.getElementById('btnAuth');
  const logoutBtn = document.getElementById('btnLogout');
  if (state.token && state.user) {
    btn.textContent = `已登录: ${state.user}`;
    logoutBtn.classList.remove('hidden');
  } else {
    btn.textContent = '登录 / 注册';
    logoutBtn.classList.add('hidden');
  }
}

async function apiFetch(path, opts = {}) {
  const headers = Object.assign({ 'Content-Type': 'application/json' }, opts.headers || {});
  if (state.token) headers['Authorization'] = `Bearer ${state.token}`;
  const res = await fetch(path, Object.assign({}, opts, { headers }));
  const text = await res.text();
  let data = {};
  try { data = JSON.parse(text); } catch { data = { raw: text }; }
  if (!res.ok) throw new Error(data.error || data.message || `HTTP ${res.status}`);
  return data;
}

async function loadPosts() {
  const kw = document.getElementById('searchInput').value.trim();
  const cat = document.getElementById('categorySelect').value;
  const sort = document.getElementById('sortSelect').value;
  const q = new URLSearchParams({
    page: String(state.page),
    page_size: String(state.pageSize),
    keyword: kw,
    category: cat,
    sort
  });
  try {
    const data = await apiFetch('/api/posts?' + q.toString());
    state.total = data.total || 0;
    const list = document.getElementById('postsList');
    const items = data.items || [];
    if (!items.length) {
      list.innerHTML = '<div class="card muted">未找到匹配的文章，试试清空筛选条件或发布一篇新文章。</div>';
    } else {
      list.innerHTML = items.map(p => `
        <article class="post-card">
          <div class="post-head">
            <h4 class="post-title" onclick="viewPost(${p.id})">${escapeHtml(p.title)}</h4>
            <span class="badge">${CAT_LABELS[p.category] || escapeHtml(p.category)}</span>
          </div>
          <div class="post-summary">${escapeHtml(p.summary || '')}</div>
          <div class="post-foot">
            <span>作者：${escapeHtml(p.author)} · 浏览 ${p.views} · ${escapeHtml(p.created_at || '')}</span>
            <div class="row-gap">
              <button class="btn btn-ghost" onclick="viewPost(${p.id})">阅读</button>
              ${state.token ? `<button class="btn btn-danger" onclick="deletePost(${p.id})">删除</button>` : ''}
            </div>
          </div>
        </article>
      `).join('');
    }
    const maxPage = Math.max(1, Math.ceil(state.total / state.pageSize));
    document.getElementById('pageInfo').textContent = `第 ${state.page} / ${maxPage} 页（共 ${state.total} 篇）`;
    document.getElementById('btnPrev').disabled = state.page <= 1;
    document.getElementById('btnNext').disabled = state.page >= maxPage;
  } catch (e) {
    showToast('加载列表失败: ' + e.message);
  }
}

async function viewPost(id) {
  try {
    const p = await apiFetch(`/api/posts/${id}`);
    document.getElementById('detailTitle').textContent = p.title;
    document.getElementById('detailMeta').textContent = `分类：${CAT_LABELS[p.category] || p.category} · 作者：${p.author} · 浏览：${p.views} · ${p.created_at}`;
    document.getElementById('detailBody').textContent = p.content;
    openModal('detailModal');
    loadPosts();
  } catch (e) {
    showToast('打开详情失败: ' + e.message);
  }
}

async function deletePost(id) {
  if (!confirm(`确认删除文章 #${id}？`)) return;
  try {
    await apiFetch(`/api/posts/${id}`, { method: 'DELETE' });
    showToast('文章已删除');
    loadPosts();
    loadOps();
  } catch (e) {
    showToast('删除失败: ' + e.message);
  }
}

async function loadOps() {
  try {
    const [h, mig, slow] = await Promise.all([
      apiFetch('/api/health'),
      apiFetch('/api/ops/migrations'),
      apiFetch('/api/ops/slow-sql')
    ]);
    document.getElementById('healthBox').innerHTML = `
      <div class="kv-row"><span>状态</span><span class="ok-dot">● 运行中</span></div>
      <div class="kv-row"><span>数据库驱动</span><span>${escapeHtml(h.db_dialect || '')}</span></div>
      <div class="kv-row"><span>NATS 队列</span><span>${h.mq_connected ? '已连接' : '本地演示模式'}</span></div>
      <div class="kv-row"><span>活跃 @消费队列</span><span>${h.mq_consumers} 个</span></div>
      <div class="kv-row"><span>Trace ID</span><span><code>${escapeHtml((h.trace_id || '').slice(0, 12))}...</code></span></div>
    `;
    const migItems = Array.isArray(mig) ? mig : [];
    document.getElementById('migrationsBox').innerHTML = migItems.map(m =>
      `<div>✓ <b>${escapeHtml(m.version)}</b> ${escapeHtml(m.name)}</div>`
    ).join('') || '无记录';
    const slowItems = Array.isArray(slow) ? slow : [];
    document.getElementById('slowSqlBox').innerHTML = slowItems.length
      ? slowItems.slice(0, 4).map(s => `<div>• ${s.elapsed_ms}ms: <code>${escapeHtml(String(s.sql || '').slice(0, 48))}</code></div>`).join('')
      : '当前无超过阈值的慢 SQL';
  } catch (e) {
    document.getElementById('healthBox').textContent = '状态加载失败: ' + e.message;
  }
}

function escapeHtml(s) {
  return String(s).replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
}

document.getElementById('btnSearch').onclick = () => { state.page = 1; loadPosts(); };
document.getElementById('categorySelect').onchange = () => { state.page = 1; loadPosts(); };
document.getElementById('sortSelect').onchange = () => { state.page = 1; loadPosts(); };
document.getElementById('btnPrev').onclick = () => { if (state.page > 1) { state.page--; loadPosts(); } };
document.getElementById('btnNext').onclick = () => { state.page++; loadPosts(); };
document.getElementById('btnRefreshOps').onclick = loadOps;

document.getElementById('btnAuth').onclick = () => openModal('authModal');
document.getElementById('btnNewPost').onclick = () => {
  if (!state.token) { showToast('请先登录（可用体验账号 demo / 123456）'); openModal('authModal'); return; }
  openModal('postModal');
};

document.getElementById('btnDoLogin').onclick = async () => {
  const username = document.getElementById('authUser').value.trim();
  const password = document.getElementById('authPass').value;
  try {
    const res = await apiFetch('/api/auth/login', { method: 'POST', body: JSON.stringify({ username, password }) });
    state.token = res.token; state.user = res.username;
    localStorage.setItem('oe_token', state.token);
    localStorage.setItem('oe_user', state.user);
    updateAuthUI(); closeModal('authModal'); loadPosts();
    showToast(`欢迎回来，${state.user}`);
  } catch (e) { showToast('登录失败: ' + e.message); }
};

document.getElementById('btnDoRegister').onclick = async () => {
  const username = document.getElementById('authUser').value.trim();
  const password = document.getElementById('authPass').value;
  try {
    const res = await apiFetch('/api/auth/register', { method: 'POST', body: JSON.stringify({ username, password }) });
    state.token = res.token; state.user = res.username;
    localStorage.setItem('oe_token', state.token);
    localStorage.setItem('oe_user', state.user);
    updateAuthUI(); closeModal('authModal'); loadPosts();
    showToast(`注册并登录成功：${state.user}`);
  } catch (e) { showToast('注册失败: ' + e.message); }
};

document.getElementById('btnLogout').onclick = () => {
  state.token = ''; state.user = '';
  localStorage.removeItem('oe_token'); localStorage.removeItem('oe_user');
  updateAuthUI(); closeModal('authModal'); loadPosts(); showToast('已退出登录');
};

document.getElementById('btnSubmitPost').onclick = async () => {
  const title = document.getElementById('postTitle').value.trim();
  const category = document.getElementById('postCategory').value;
  const summary = document.getElementById('postSummary').value.trim();
  const content = document.getElementById('postContent').value.trim();
  if (!title || !content) { showToast('请填写标题与正文'); return; }
  try {
    await apiFetch('/api/posts', { method: 'POST', body: JSON.stringify({ title, category, summary, content }) });
    document.getElementById('postTitle').value = '';
    document.getElementById('postSummary').value = '';
    document.getElementById('postContent').value = '';
    closeModal('postModal');
    state.page = 1;
    loadPosts(); loadOps();
    showToast('发布成功！');
  } catch (e) { showToast('发布失败: ' + e.message); }
};

document.getElementById('btnPresign').onclick = async () => {
  const key = document.getElementById('s3Key').value.trim();
  const content_type = document.getElementById('s3Mime').value.trim() || 'application/octet-stream';
  try {
    const res = await apiFetch('/api/storage/presign', { method: 'POST', body: JSON.stringify({ key, content_type, expires_sec: 900 }) });
    const box = document.getElementById('presignResult');
    box.classList.remove('hidden');
    box.innerHTML = `<div><b>PUT 直传链:</b><br/>${escapeHtml(res.put_url)}</div><hr style="border-color:#2c3244"/><div><b>GET 下载链:</b><br/>${escapeHtml(res.get_url)}</div>`;
    showToast('AWS SigV4 预签名已生成');
  } catch (e) { showToast('签发失败: ' + e.message); }
};

updateAuthUI();
loadPosts();
loadOps();
