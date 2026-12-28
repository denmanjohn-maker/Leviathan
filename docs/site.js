// Leviathan web page. Two conveniences on top of a page that works without them:
// the tour's panels become tabs, and the download buttons point straight at the newest installer.
(function () {
  'use strict';

  // ---- Tour: the panels become tabs, lettered like the plug-in's own page tabs.
  function buildTabs(tour) {
    var panels = Array.prototype.slice.call(tour.querySelectorAll('.panel[data-tab]'));
    if (panels.length < 2) return;

    var list = document.createElement('div');
    list.className = 'tabs';
    list.setAttribute('role', 'tablist');
    list.setAttribute('aria-label', 'Pages of the plug-in');

    var tabs = panels.map(function (panel, i) {
      var tab = document.createElement('button');
      tab.type = 'button';
      tab.id = panel.id + '-tab';
      tab.textContent = panel.getAttribute('data-tab');
      tab.setAttribute('role', 'tab');
      tab.setAttribute('aria-controls', panel.id);
      panel.setAttribute('role', 'tabpanel');
      panel.setAttribute('aria-labelledby', tab.id);
      var title = panel.querySelector('.panel__title');
      if (title) title.classList.add('visually-hidden');
      tab.addEventListener('click', function () { select(i, false); });
      tab.addEventListener('keydown', function (event) {
        var next = { ArrowRight: i + 1, ArrowLeft: i - 1, Home: 0, End: panels.length - 1 }[event.key];
        if (next === undefined) return;
        event.preventDefault();
        select((next + panels.length) % panels.length, true);
      });
      list.appendChild(tab);
      return tab;
    });

    function select(index, focus) {
      tabs.forEach(function (tab, i) {
        var on = i === index;
        tab.setAttribute('aria-selected', on ? 'true' : 'false');
        tab.tabIndex = on ? 0 : -1;
        panels[i].hidden = !on;
      });
      if (focus) tabs[index].focus();
    }

    // A link to one page of the tour (#page-cab) opens that page.
    function fromHash() {
      var index = panels.findIndex(function (panel) { return '#' + panel.id === location.hash; });
      if (index < 0) return false;
      select(index, false);
      return true;
    }

    tour.insertBefore(list, panels[0]);
    tour.classList.add('is-tabbed');
    if (!fromHash()) select(0, false);
    window.addEventListener('hashchange', fromHash);
  }

  Array.prototype.forEach.call(document.querySelectorAll('[data-tabs]'), buildTabs);

  // ---- Download: ask GitHub for the newest release, and link the buttons to its signed installer.
  // Without an answer the buttons keep their link to the release page.
  var repo = 'denmanjohn-maker/Leviathan';
  var downloads = 'https://github.com/' + repo + '/releases/download/';

  function megabytes(bytes) {
    var mb = bytes / 1048576;
    return (mb >= 10 ? Math.round(mb) : Math.round(mb * 10) / 10) + ' MB';
  }

  function useRelease(release) {
    if (!release || !Array.isArray(release.assets)) return;
    var installer = release.assets.find(function (asset) {
      return typeof asset.name === 'string' && /-macOS\.pkg$/.test(asset.name)
          && typeof asset.browser_download_url === 'string' && asset.browser_download_url.indexOf(downloads) === 0;
    });
    if (!installer) return;

    Array.prototype.forEach.call(document.querySelectorAll('a[data-download]'), function (link) {
      link.href = installer.browser_download_url;
    });

    var version = /^v\d+(\.\d+){1,2}$/.test(release.tag_name || '') ? release.tag_name.slice(1) : '';
    var facts = [];
    if (version) facts.push('Version ' + version);
    if (installer.size > 0) facts.push(megabytes(installer.size));
    facts.push('Free');
    Array.prototype.forEach.call(document.querySelectorAll('[data-release]'), function (node) {
      node.textContent = facts.join(' · ');
    });
  }

  if (window.fetch) {
    fetch('https://api.github.com/repos/' + repo + '/releases/latest', { headers: { Accept: 'application/vnd.github+json' } })
      .then(function (response) { return response.ok ? response.json() : null; })
      .then(useRelease)
      .catch(function () { /* the release page link stays */ });
  }
})();
