// httpd's page script (8.6b4): upload, new folder, rename, delete, drag & drop.
// Plain JavaScript; only the methods GET, PUT, DELETE, MKCOL and MOVE of httpd.
(function () {
  'use strict';
  var body = document.body;
  var base = body.getAttribute('data-path');
  if (body.getAttribute('data-writable') !== '1') return;

  var status = document.createElement('div');
  status.id = 'status';
  var bar = document.createElement('div');
  bar.id = 'bar';
  var drop = document.createElement('div');
  drop.id = 'drop';
  drop.textContent = 'Drop to upload to ' + base;
  var panel = document.createElement('div');
  panel.id = 'uploads';
  var table = document.querySelector('table');
  body.insertBefore(status, table);
  body.insertBefore(bar, table);
  body.insertBefore(drop, table);
  body.insertBefore(panel, table);

  function say(text) { status.textContent = text; }
  function url(name) { return base + encodeURIComponent(name); }
  function badName(name) {
    if (name === null) return true;
    if (name === '' || name.indexOf('/') >= 0) {
      say('Invalid name: it must not be empty or contain "/"');
      return true;
    }
    return false;
  }

  function act(method, path, headers, what) {
    say('');
    return fetch(path, { method: method, headers: headers || {} }).then(function (r) {
      if (!r.ok) {
        return r.text().then(function (t) {
          say(what + ': ' + r.status + ' ' + t.trim());
          return false;
        });
      }
      location.reload();
      return true;
    }, function () { say(what + ': connection failed'); return false; });
  }

  function button(parent, label, fn) {
    var b = document.createElement('button');
    b.textContent = label;
    b.onclick = fn;
    parent.appendChild(b);
  }

  button(bar, 'Upload', function () { input.click(); });
  button(bar, 'New folder', function () {
    var name = prompt('New folder name:');
    if (badName(name)) return;
    act('MKCOL', url(name), null, 'New folder');
  });
  var input = document.createElement('input');
  input.type = 'file';
  input.multiple = true;
  input.style.display = 'none';
  input.onchange = function () { upload(Array.prototype.slice.call(input.files)); input.value = ''; };
  bar.appendChild(input);

  var rows = document.querySelectorAll('tr[data-name]');
  Array.prototype.forEach.call(rows, function (row) {
    var name = row.getAttribute('data-name');
    var isDir = row.getAttribute('data-dir') === '1';
    var td = document.createElement('td');
    td.className = 'act';
    button(td, 'Rename', function () {
      var nn = prompt('Rename "' + name + '" to:', name);
      if (nn === null || nn === name || badName(nn)) return;
      var dest = location.pathname.replace(/[^\/]*$/, '') + encodeURIComponent(nn);
      act('MOVE', url(name), { 'Destination': dest }, 'Rename');
    });
    button(td, 'Delete', function () {
      var text = 'Delete "' + name + '"' + (isDir ? ' and everything in it' : '') + '?';
      if (confirm(text)) act('DELETE', url(name), null, 'Delete');
    });
    row.appendChild(td);
  });

  var queue = [], running = false, failed = false;

  function upload(files) {
    var existing = {};
    Array.prototype.forEach.call(document.querySelectorAll('tr[data-dir="0"]'), function (r) {
      existing[r.getAttribute('data-name')] = true;
    });
    var dup = files.filter(function (f) { return existing[f.name]; });
    if (dup.length && !confirm('Replace ' + dup.length + ' file' + (dup.length > 1 ? 's' : '') +
        ': ' + dup.map(function (f) { return f.name; }).join(', ') + '?')) {
      files = files.filter(function (f) { return !existing[f.name]; });
    }
    files.forEach(function (f) { queue.push(f); });
    if (!running) next();
  }

  function next() {
    var file = queue.shift();
    if (!file) {
      running = false;
      if (!failed) location.reload();
      else {
        var a = document.createElement('a');
        a.href = location.href;
        a.textContent = 'Reload';
        panel.appendChild(a);
      }
      return;
    }
    running = true;
    var line = document.createElement('div');
    var label = document.createElement('span');
    label.textContent = file.name;
    var prog = document.createElement('progress');
    prog.max = 100;
    prog.value = 0;
    var info = document.createElement('span');
    info.textContent = '0%';
    line.appendChild(label);
    line.appendChild(prog);
    line.appendChild(info);
    panel.appendChild(line);
    function end(text, bad) {
      info.textContent = text;
      if (bad) failed = true;
      next();
    }
    var x = new XMLHttpRequest();
    x.open('PUT', url(file.name));
    x.upload.onprogress = function (e) {
      if (!e.lengthComputable) return;
      var p = Math.floor(e.loaded * 100 / e.total);
      prog.value = p;
      info.textContent = p + '%';
    };
    x.onload = function () {
      if (x.status >= 200 && x.status < 300) { prog.value = 100; end('done', false); }
      else end(x.status + ' ' + x.responseText.trim(), true);
    };
    x.onerror = function () { end('connection failed', true); };
    x.send(file);
  }

  // Only files are dropped: a folder entry is named in the status line and skipped.
  var depth = 0;
  window.addEventListener('dragenter', function (e) { e.preventDefault(); depth++; body.classList.add('drag'); });
  window.addEventListener('dragleave', function () { if (--depth <= 0) { depth = 0; body.classList.remove('drag'); } });
  window.addEventListener('dragover', function (e) { e.preventDefault(); });
  window.addEventListener('drop', function (e) {
    e.preventDefault();
    depth = 0;
    body.classList.remove('drag');
    var files = [], dirs = [];
    var items = e.dataTransfer.items;
    for (var i = 0; i < e.dataTransfer.files.length; i++) {
      var ent = items && items[i] && items[i].webkitGetAsEntry ? items[i].webkitGetAsEntry() : null;
      if (ent && ent.isDirectory) dirs.push(e.dataTransfer.files[i].name);
      else files.push(e.dataTransfer.files[i]);
    }
    if (dirs.length) say('Folders are not uploaded: ' + dirs.join(', '));
    if (files.length) upload(files);
  });
})();
