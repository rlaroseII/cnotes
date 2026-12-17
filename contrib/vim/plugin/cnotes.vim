" cnotes.vim - completion for cnotes / Obsidian vaults in Vim
" Typing [[ offers note names, [[Note# its headings, [[Note#^ its block
" ids, and #word your tags. Active in Markdown files inside a vault.
" :CnotesPasteImage puts the clipboard's picture into the vault.
" See :help cnotes.  Part of cnotes (MIT license).

if exists('g:loaded_cnotes') || &compatible || v:version < 800
  finish
endif
let g:loaded_cnotes = 1

let g:cnotes_bin = get(g:, 'cnotes_bin', 'cnotes')
let g:cnotes_close_brackets = get(g:, 'cnotes_close_brackets', 1)
let g:cnotes_auto = get(g:, 'cnotes_auto', 1)

" The clipboard's picture (or a file manager's copied files) into the
" vault's attachment folder, its link where the cursor is.
command! CnotesPasteImage call cnotes#paste_image()

augroup cnotes
  autocmd!
  autocmd BufRead,BufNewFile *.md call cnotes#setup()
augroup END
