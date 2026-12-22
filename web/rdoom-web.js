// rdoom-web.js - linked into the browser build (--post-js): what DOOM
// saves (savegames, .doomrc, recorded demos) kept in the browser's
// IndexedDB, as the Pi keeps it on the SD card. (After raspberry-quake's
// web/rquake-web.js.)
//
// M_WriteFile (m_misc.c) calls Module.rdoomStoreFile(path) whenever it has
// written a file (each is written whole, then renamed into place). The page
// calls Module.rdoomRestore() (a promise) after putting the WADs in the
// file system and before callMain, so DOOM finds its settings and saves
// where it left them.
//
// Files are keyed by their path in the module's file system (e.g.
// /saves/doom1/doomsav0.dsg), in the database "rdoom", store "files". A
// page that hosts more than one copy of the game can set
// Module.rdoomStoreName.

(function () {
  // The database, open from rdoomRestore on: a file written as the page
  // goes away (the settings, on pagehide) must be on its way to the
  // browser before that event returns; opening it first is too late.
  var db = null;

  function open() {
    if (db)
      return Promise.resolve(db);
    return new Promise(function (resolve, reject) {
      if (!self.indexedDB)
        return reject(new Error('no IndexedDB'));
      var req = indexedDB.open(Module['rdoomStoreName'] || 'rdoom', 1);
      req.onupgradeneeded = function () { req.result.createObjectStore('files'); };
      req.onsuccess = function () {
        db = req.result;
        db.onclose = db.onversionchange = function () {
          if (db)
            db.close();
          db = null;
        };
        resolve(db);
      };
      req.onerror = function () { reject(req.error); };
    });
  }

  Module['rdoomStoreFile'] = function (path) {
    // DOOM saves in its save folder, by a relative name
    if (path[0] !== '/')
      path = FS.cwd().replace(/\/$/, '') + '/' + path;
    // built sight tables: large, and made again when needed
    if (path.indexOf('/cache/') >= 0)
      return;
    var data;
    try {
      data = FS.readFile(path);
    } catch (e) {
      return;
    }
    function failed(e) {
      console.warn('rdoom: couldn\'t keep ' + path + ': ' + e);
    }
    function put(d) {
      var tx = d.transaction('files', 'readwrite');
      tx.onabort = function () { failed(tx.error); };   // (no room, say)
      tx.objectStore('files').put(data, path);
      if (tx.commit)
        tx.commit();            // now, not once the page is next idle
    }
    try {
      if (db)
        return put(db);
    } catch (e) {
      db = null;                // (the browser closed it: open it again)
    }
    open().then(put).catch(failed);
  };

  Module['rdoomRestore'] = function () {
    return open().then(function (d) {
      return new Promise(function (resolve) {
        var tx = d.transaction('files', 'readonly');
        var req = tx.objectStore('files').openCursor();
        var n = 0;
        req.onsuccess = function () {
          var c = req.result;
          if (!c)
            return;
          var path = String(c.key);
          try {
            FS.mkdirTree(path.slice(0, path.lastIndexOf('/')) || '/');
            FS.writeFile(path, c.value);
            n++;
          } catch (e) {
            console.warn('rdoom: couldn\'t restore ' + path + ': ' + e);
          }
          c.continue();
        };
        tx.oncomplete = tx.onabort = function () { resolve(n); };
      });
    }).catch(function (e) {
      console.warn('rdoom: no saved files: ' + e);
      return 0;
    });
  };
})();
