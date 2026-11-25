// A footer on each page, giving the manual's title, which carries the
// version of the tools it describes (the `manual` target sets it).

(function () {
    'use strict';

    const title = document.querySelector('.menu-title');
    const main = document.querySelector('#mdbook-content main');
    if (!title || !main) {
        return;
    }
    const footer = document.createElement('footer');
    footer.className = 'manual-footer';
    footer.textContent = title.textContent.trim();
    main.after(footer);
})();
