" cnotes.vim - see plugin/cnotes.vim and :help cnotes

" The vault a file belongs to: $CNOTES_VAULT (set when cnotes opens the
" editor), else the nearest folder above it with .obsidian, else cnotes's
" default vault if the file is inside it. '' if none.
function! s:find_vault(file) abort
  let l:file = fnamemodify(a:file, ':p')
  let l:env = $CNOTES_VAULT
  if l:env !=# ''
    let l:root = fnamemodify(l:env, ':p')
    if stridx(l:file, l:root) == 0
      return l:root
    endif
  endif
  let l:dot = finddir('.obsidian', fnamemodify(l:file, ':h') . ';')
  if l:dot !=# ''
    return fnamemodify(l:dot, ':p:h:h') . '/'
  endif
  if !executable(g:cnotes_bin)
    return ''
  endif
  for l:line in systemlist(shellescape(g:cnotes_bin) . ' config')
    let l:m = matchlist(l:line, '^vault\s\+\(.\+\)$')
    if !empty(l:m) && v:shell_error == 0
      let l:root = fnamemodify(l:m[1], ':p')
      if isdirectory(l:root) && stridx(l:file, l:root) == 0
        return l:root
      endif
    endif
  endfor
  return ''
endfunction

" The vault of `file`, for a command run before cnotes#setup saw the buffer.
function! cnotes#setup_for(file) abort
  if !executable(g:cnotes_bin)
    return
  endif
  let l:root = s:find_vault(a:file)
  if l:root !=# ''
    let b:cnotes_vault = l:root
  endif
endfunction

function! cnotes#setup() abort
  if !executable(g:cnotes_bin)
    return
  endif
  let l:root = s:find_vault(expand('<afile>'))
  if l:root ==# ''
    return
  endif
  let b:cnotes_vault = l:root
  setlocal omnifunc=cnotes#complete
  call s:line_numbers()
  if g:cnotes_auto
    augroup cnotes_buffer
      autocmd! * <buffer>
      autocmd InsertCharPre <buffer> call s:char_typed()
      autocmd CompleteDone <buffer> call s:done()
      autocmd InsertLeave <buffer> call s:restore_cot()
    augroup END
  endif
endfunction

" Line numbers as cnotes shows them: opened from cnotes, it says (on or off,
" as # left them); otherwise only line_numbers = on in its settings (or
" Obsidian's "Show line number") turns them on, and your vimrc decides.
function! s:line_numbers() abort
  if $CNOTES_LINE_NUMBERS ==# '1'
    setlocal number
  elseif $CNOTES_LINE_NUMBERS ==# '0'
    setlocal nonumber
  elseif $CNOTES_LINE_NUMBERS ==# ''
    let l:out = system(shellescape(g:cnotes_bin) . ' --vault ' . shellescape(b:cnotes_vault)
          \ . ' config')
    if !v:shell_error && l:out =~# '\nline_numbers\s\+on\>'
      setlocal number
    endif
  endif
endfunction

function! s:run(args) abort
  let l:cmd = shellescape(g:cnotes_bin) . ' --vault ' . shellescape(b:cnotes_vault)
  for l:a in a:args
    let l:cmd .= ' ' . shellescape(l:a)
  endfor
  let l:out = system(l:cmd)
  if v:shell_error
    return []
  endif
  try
    return json_decode(l:out)
  catch
    return []
  endtry
endfunction

" Where a [[ link that is still open before the cursor starts, or -1.
function! s:link_start(before) abort
  let l:i = strridx(a:before, '[[')
  if l:i < 0 || stridx(a:before, ']]', l:i) >= 0
    return -1
  endif
  return l:i + 2
endfunction

" ------------------------------------------------------------ completion

let s:pending = 0     " a completion was asked for and has not started yet

" Is line lnum inside the frontmatter: after the --- on line 1 and before
" the closing one? (A lone --- at the top is a divider, not frontmatter.)
function! s:in_frontmatter(lnum) abort
  if a:lnum < 2 || getline(1) !~# '^---\s*$' || getline(a:lnum) =~# '^\(---\|\.\.\.\)\s*$'
    return 0
  endif
  for l:n in range(2, a:lnum - 1)
    if getline(l:n) =~# '^\(---\|\.\.\.\)\s*$'
      return 0
    endif
  endfor
  for l:n in range(a:lnum + 1, line('$'))   " and it is closed below
    if getline(l:n) =~# '^\(---\|\.\.\.\)\s*$'
      return 1
    endif
  endfor
  return 0
endfunction

" The property a list item ("  - x") on line lnum belongs to.
function! s:list_owner(lnum) abort
  let l:n = a:lnum - 1
  while l:n > 1
    let l:m = matchlist(getline(l:n), '^\([^ \t#-][^:]*\):\s*$')
    if !empty(l:m)
      return l:m[1]
    elseif getline(l:n) !~# '^\s*-\s'
      return ''
    endif
    let l:n -= 1
  endwhile
  return ''
endfunction

function! cnotes#complete(findstart, base) abort
  if a:findstart
    let s:pending = 0
    let l:before = strpart(getline('.'), 0, col('.') - 1)
    if s:in_frontmatter(line('.'))
      if l:before =~# '^[^ \t#:-][^:]*$' || l:before ==# ''
        let s:mode = 'propname'
        return 0
      endif
      let l:m = matchlist(l:before, '^\([^ \t#-][^:]*\):\s\+\(\[\(.*,\s*\)\=\)\=')
      if !empty(l:m)
        let s:prop = substitute(l:m[1], '^["'']\|["'']$', '', 'g')
        let s:mode = 'propvalue'
        return len(l:m[0])
      endif
      let l:m = matchlist(l:before, '^\s*-\s\+')
      if !empty(l:m)
        let s:prop = s:list_owner(line('.'))
        let s:mode = s:prop ==# '' ? '' : 'propvalue'
        return s:mode ==# '' ? -3 : len(l:m[0])
      endif
      let s:mode = ''
      return -3
    endif
    let l:ls = s:link_start(l:before)
    if l:ls >= 0
      let l:inner = strpart(l:before, l:ls)
      if l:inner =~# '|'                    " typing the alias: nothing to offer
        let s:mode = ''
        return -3
      endif
      let l:hash = strridx(l:inner, '#')
      if l:hash >= 0
        let s:note = strpart(l:inner, 0, l:hash)
        let l:rest = strpart(l:inner, l:hash + 1)
        let s:mode = l:rest =~# '^\^' ? 'block' : 'heading'
        return l:ls + l:hash + 1 + (s:mode ==# 'block' ? 1 : 0)
      endif
      let s:mode = 'note'
      return l:ls
    endif
    let l:tag = matchstrpos(l:before, '\%(^\|[[:space:](]\)\zs#[^[:space:]#]*$')
    if l:tag[1] >= 0
      let s:mode = 'tag'
      return l:tag[1]
    endif
    let s:mode = ''
    return -3
  endif
  if s:mode ==# 'note'
    return s:notes(a:base)
  elseif s:mode ==# 'heading' || s:mode ==# 'block'
    return s:headings(s:note, a:base, s:mode ==# 'block')
  elseif s:mode ==# 'tag'
    return s:tags(a:base)
  elseif s:mode ==# 'propname'
    return s:prop_names(a:base)
  elseif s:mode ==# 'propvalue'
    return s:prop_values(s:prop, a:base)
  endif
  return []
endfunction

function! s:prop_names(base) abort
  let l:have = {}                           " names this note already has
  for l:n in range(2, line('.') - 1) + range(line('.') + 1, line('$'))
    if getline(l:n) =~# '^\(---\|\.\.\.\)\s*$'
      break
    endif
    let l:k = matchstr(getline(l:n), '^[^ \t#-][^:]*\ze:')
    if l:k !=# ''
      let l:have[tolower(l:k)] = 1
    endif
  endfor
  let l:items = []
  for l:p in s:run(['properties', '--json'])
    if has_key(l:have, tolower(l:p.name))
      continue
    endif
    call add(l:items, {'word': l:p.name, 'menu': l:p.type . ', ' . l:p.count
          \ . (l:p.count == 1 ? ' note' : ' notes'), 'icase': 1, 'user_data': 'cnotes:propname'})
  endfor
  return s:rank(l:items, a:base, 'word')
endfunction

" A value as YAML needs it: quoted when it is a link or would read
" differently, such as "[[Sarah]]" or "1977" for a text property.
function! s:yaml_value(v) abort
  if a:v =~# '^\[\[\|^[#&*!|>%@`{}\[]\|: \| #\|^\s\|\s$'
    return '"' . escape(a:v, '"\') . '"'
  endif
  return a:v
endfunction

function! s:prop_values(name, base) abort
  let l:values = []
  let l:type = 'text'
  for l:p in s:run(['properties', '--json'])
    if tolower(l:p.name) ==# tolower(a:name)
      let l:values = l:p.values
      let l:type = l:p.type
    endif
  endfor
  if tolower(a:name) ==# 'tags'
    let l:values = map(s:run(['tags', '--json']), 'v:val.tag')
  endif
  let l:items = []
  if l:type ==# 'checkbox'
    let l:values = ['true', 'false']
  elseif l:type ==# 'date'
    call insert(l:values, strftime('%Y-%m-%d'))
  endif
  let l:seen = {}
  for l:v in l:values
    if has_key(l:seen, l:v)
      continue
    endif
    let l:seen[l:v] = 1
    let l:w = l:type ==# 'number' || l:type ==# 'checkbox' ? l:v : s:yaml_value(l:v)
    call add(l:items, {'word': l:w, 'abbr': l:v, 'menu': l:type, 'icase': 1,
          \ 'user_data': 'cnotes:tag'})
  endfor
  return s:rank(l:items, a:base, 'abbr')
endfunction

" Prefix matches first, then other substring matches, ignoring case.
function! s:rank(items, base, key) abort
  if a:base ==# ''
    return a:items
  endif
  let l:b = tolower(a:base)
  let l:first = []
  let l:then = []
  for l:it in a:items
    let l:k = tolower(l:it[a:key])
    if stridx(l:k, l:b) == 0
      call add(l:first, l:it)
    elseif stridx(l:k, l:b) > 0
      call add(l:then, l:it)
    endif
  endfor
  return l:first + l:then
endfunction

" Notes are offered by title, so typing narrows the list by name. Of notes
" sharing a title, [[Title]] means the one with the shortest path (as in
" Obsidian); picking another writes its path instead.
function! s:notes(base) abort
  let l:notes = s:run(['list', '--json'])
  let l:shortest = {}
  for l:n in l:notes
    let l:t = tolower(l:n.title)
    if !has_key(l:shortest, l:t) || len(l:n.rel) < len(l:shortest[l:t])
      let l:shortest[l:t] = l:n.rel
    endif
  endfor
  let l:items = []
  for l:n in l:notes
    let l:plain = l:shortest[tolower(l:n.title)] ==# l:n.rel
    let l:link = l:plain ? l:n.title : l:n.rel
    let l:dir = fnamemodify(l:n.rel, ':h')
    call add(l:items, {'word': l:n.title, 'menu': l:dir ==# '.' ? '' : l:dir . '/',
          \ 'icase': 1, 'dup': 1, 'user_data': l:plain ? 'cnotes:note' : 'cnotes:path:' . l:n.rel})
    for l:al in l:n.aliases
      call add(l:items, {'word': l:al, 'menu': '-> ' . l:link, 'icase': 1, 'dup': 1,
            \ 'user_data': 'cnotes:alias:' . l:link})
    endfor
  endfor
  return s:rank(l:items, a:base, 'word')
endfunction

" Headings of the buffer itself, for [[#...]]: read from the unsaved text.
function! s:own_headings() abort
  let l:out = []
  let l:fence = ''
  let l:lnum = 0
  for l:line in getline(1, '$')
    let l:lnum += 1
    let l:f = matchstr(l:line, '^ \{0,3}\zs\(`\{3,}\|\~\{3,}\)')
    if l:f !=# ''
      if l:fence ==# ''
        let l:fence = l:f
      elseif l:f[0] ==# l:fence[0] && len(l:f) >= len(l:fence)
        let l:fence = ''
      endif
      continue
    endif
    if l:fence !=# ''
      continue
    endif
    let l:m = matchlist(l:line, '^ \{0,3}\(#\{1,6}\)\s\+\(.\{-}\)\%(\s\+#\+\)\=\s*$')
    if !empty(l:m)
      call add(l:out, {'line': l:lnum, 'level': len(l:m[1]), 'heading': l:m[2]})
      continue
    endif
    let l:b = matchstr(l:line, '\%(^\|\s\)\^\zs[A-Za-z0-9-]\+\ze\s*$')
    if l:b !=# ''
      call add(l:out, {'line': l:lnum, 'block': l:b})
    endif
  endfor
  return l:out
endfunction

function! s:headings(note, base, blocks) abort
  let l:list = a:note ==# '' ? s:own_headings() : s:run(['headings', a:note, '--json'])
  let l:items = []
  for l:h in l:list
    if a:blocks && has_key(l:h, 'block')
      call add(l:items, {'word': l:h.block, 'menu': 'line ' . l:h.line, 'icase': 1,
            \ 'user_data': 'cnotes:heading'})
    elseif !a:blocks && has_key(l:h, 'heading')
      call add(l:items, {'word': l:h.heading, 'menu': repeat('#', l:h.level), 'icase': 1,
            \ 'user_data': 'cnotes:heading'})
    endif
  endfor
  return s:rank(l:items, a:base, 'word')
endfunction

function! s:tags(base) abort
  let l:items = []
  for l:t in s:run(['tags', '--json'])
    call add(l:items, {'word': '#' . l:t.tag, 'menu': l:t.count . (l:t.count == 1 ? ' note' : ' notes'),
          \ 'icase': 1, 'user_data': 'cnotes:tag'})
  endfor
  return s:rank(l:items, a:base, 'word')
endfunction

" ------------------------------------------------- automatic completion

" Opens the list; `before` is typed first (the closing ]]).
function! s:start(before) abort
  if !exists('s:saved_cot')
    let s:saved_cot = &completeopt
  endif
  " show the list without inserting the first match, so typing narrows it
  let &completeopt = 'menuone,noinsert' . (has('patch-9.1.0463') ? ',fuzzy' : '')
  let s:pending = 1
  " CTRL-X CTRL-Z first ends a completion that is still open: CTRL-X CTRL-O
  " in the middle of one would only step through the old list
  call feedkeys(a:before . "\<C-x>\<C-z>\<C-x>\<C-o>", 'n')
endfunction

function! s:restore_cot() abort
  let s:pending = 0
  if exists('s:saved_cot')
    let &completeopt = s:saved_cot
    unlet s:saved_cot
  endif
endfunction

function! s:char_typed() abort
  if pumvisible() && v:char !~# '[#^]'
    return
  endif
  if getchar(1)                             " more keys waiting (a paste): stay out
    return
  endif
  let l:line = getline('.')
  let l:before = strpart(l:line, 0, col('.') - 1)
  let l:after = strpart(l:line, col('.') - 1)
  if v:char ==# '[' && l:before =~# '\[$' && l:before !~# '\[\[$'
    let l:close = g:cnotes_close_brackets && l:after !~# '^\]\]'
    call s:start(l:close ? "]]\<Left>\<Left>" : '')
  elseif (v:char ==# '#' || v:char ==# '^') && s:link_start(l:before) >= 0
    if v:char ==# '^' && l:before !~# '#$'
      return
    endif
    call s:start('')
  elseif s:in_frontmatter(line('.'))
    " properties: a name at the start of a line, a value after "name: " or "- "
    if (l:before ==# '' && v:char !~# '[ \t#:-]') ||
          \ (v:char ==# ' ' && (l:before =~# '^[^ \t#-][^:]*:$' || l:before =~# '^\s*-$'))
      call s:start('')
    endif
  elseif v:char ==# '#' && l:before =~# '\S' && l:before =~# '[[:space:](]$'
    call s:start('')                        " a tag (not a heading at line start)
  endif
endfunction

" After picking: an alias becomes [[Title|Alias]], and the cursor moves past
" the closing ]] of a finished link.
function! s:done() abort
  if s:pending                              " the next list is on its way: [[Note#
    return
  endif
  call s:restore_cot()
  let l:it = get(v:, 'completed_item', {})
  if empty(l:it) || type(l:it.user_data) != v:t_string || l:it.user_data !~# '^cnotes:'
    return
  endif
  let l:kind = l:it.user_data
  if l:kind ==# 'cnotes:tag'
    return
  endif
  if l:kind ==# 'cnotes:propname'
    if strpart(getline('.'), col('.') - 1, 1) !=# ':'
      call feedkeys(': ', 'n')              " the space then offers its values
    endif
    return
  endif
  let l:line = getline('.')
  let l:col = col('.') - 1                  " byte index just after the word
  if l:kind =~# '^cnotes:\(alias\|path\):'
    let l:target = substitute(l:kind, '^cnotes:\(alias\|path\):', '', '')
    let l:start = l:col - len(l:it.word)
    let l:pipe = l:line =~# '^\s*|' ? '\|' : '|'   " inside a table
    let l:new = l:kind =~# '^cnotes:path:' ? l:target : l:target . l:pipe . l:it.word
    call setline('.', strpart(l:line, 0, l:start) . l:new . strpart(l:line, l:col))
    let l:col = l:start + len(l:new)
    let l:line = getline('.')
  endif
  if strpart(l:line, l:col, 2) ==# ']]'
    call cursor(line('.'), l:col + 3)
  else
    call cursor(line('.'), l:col + 1)
  endif
endfunction

" :CnotesPasteImage - cnotes attach --clipboard --print saves the clipboard's
" picture (or copied files) into the vault's attachment folder and prints
" the links; they go in after the cursor (one link: in the line; several:
" a line each below it).
function! cnotes#paste_image() abort
  call s:attach(['--clipboard'])
endfunction

" :CnotesAttach FILE...: files into the vault, their links at the cursor.
function! cnotes#attach(...) abort
  if a:0 == 0
    echohl ErrorMsg | echomsg 'cnotes: name a file: :CnotesAttach ~/Downloads/report.pdf' | echohl None
    return
  endif
  let l:files = []
  for l:f in a:000
    let l:path = fnamemodify(expand(l:f), ':p')
    if !filereadable(l:path)
      echohl ErrorMsg | echomsg 'cnotes: no file ' . l:f | echohl None
      return
    endif
    call add(l:files, l:path)
  endfor
  call s:attach(l:files)
endfunction

" Runs `cnotes attach NOTE ARGS --print` for this buffer's note and puts
" what it prints (the links) after the cursor. The note on disk is left
" alone: the links go into the buffer, saved with it.
function! s:attach(args) abort
  if !exists('b:cnotes_vault')
    call cnotes#setup_for(expand('%:p'))
  endif
  if !exists('b:cnotes_vault') || !executable(g:cnotes_bin)
    echohl ErrorMsg | echomsg 'cnotes: this file is not in a vault' | echohl None
    return
  endif
  let l:file = expand('%:p')
  if !filereadable(l:file)
    echohl ErrorMsg | echomsg 'cnotes: write the note first (:w), then attach' | echohl None
    return
  endif
  let l:rel = fnamemodify(l:file, ':r')[len(b:cnotes_vault):]
  let l:cmd = shellescape(g:cnotes_bin) . ' --vault ' . shellescape(b:cnotes_vault)
        \ . ' attach ' . shellescape(l:rel)
  for l:a in a:args
    let l:cmd .= ' ' . (l:a =~# '^--' ? l:a : shellescape(l:a))
  endfor
  let l:out = systemlist(l:cmd . ' --print')
  if v:shell_error || empty(l:out)
    echohl ErrorMsg
    echomsg 'cnotes: ' . substitute(join(l:out, ' '), '^cnotes: ', '', '')
    echohl None
    return
  endif
  let l:save = [getreg('z'), getregtype('z')]
  call setreg('z', len(l:out) == 1 ? l:out[0] : l:out, len(l:out) == 1 ? 'c' : 'l')
  normal! "zp
  call setreg('z', l:save[0], l:save[1])
  echomsg 'cnotes: ' . (len(l:out) == 1 ? l:out[0] : len(l:out) . ' files') . ' added'
endfunction
