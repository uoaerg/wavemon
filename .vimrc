" Project-local Vim settings for wavemon, matching .clang-format.
"
" Vim reads this file when started in this directory with 'exrc' set (it is set
" in ~/.vimrc). Add 'set secure' after 'set exrc' there, so that local vimrc
" files cannot run shell commands or write files.
"
" Mapping of the .clang-format options:
"   IndentWidth: 4, UseTab: Never     -> expandtab, shiftwidth=4, softtabstop=4
"   TabWidth: 4                       -> tabstop=4 (how existing tabs are counted)
"   ContinuationIndentWidth: 4        -> cinoptions +4, W4
"   IndentCaseLabels: false           -> cinoptions :0
"   IndentGotoLabels: false           -> cinoptions L0 (labels in column 0)
"   AlignAfterOpenBracket: Align      -> cinoptions (0, u0
"   BreakBeforeBraces: Linux          -> cinoptions t0 (no indent of return types)
"   ColumnLimit: 100                  -> textwidth=100 (comments only)
"   ReflowComments: false             -> no automatic re-wrapping of comment paragraphs
"
" Formatting itself is left to clang-format (via clang-format.py):
"   <C-K>        format the current line (normal mode) or selection (visual mode)
"   :ClangFormat format the whole file
"   on write     format the lines changed since the last write; turn this off
"                with ':let g:wavemon_format_on_save = 0'

let s:dir = fnamemodify(resolve(expand('<sfile>:p')), ':h')
" Files left as they are: the kernel header is copied verbatim.
let s:excluded = [s:dir . '/nl80211.h']
let s:clang_format_py = get(glob('/usr/share/clang/clang-format-*/clang-format.py', 0, 1), -1, '')

if !exists('g:wavemon_format_on_save')
  let g:wavemon_format_on_save = 1
endif

function! s:WavemonC() abort
  setlocal expandtab shiftwidth=4 softtabstop=4 tabstop=4
  setlocal cindent cinoptions=:0,l1,t0,+4,(0,u0,W4,L0,m1
  setlocal textwidth=100
  " Auto-wrap comments (c), continue them (r, o), allow gq (q), join their
  " leaders (j); never auto-wrap code (no t), never reflow paragraphs (no a).
  setlocal formatoptions=croqj

  if has('python3') && s:clang_format_py !=# ''
    execute 'nnoremap <buffer> <silent> <C-K> :py3file ' . s:clang_format_py . '<CR>'
    execute 'vnoremap <buffer> <silent> <C-K> :py3file ' . s:clang_format_py . '<CR>'
    execute 'inoremap <buffer> <silent> <C-K> <C-O>:py3file ' . s:clang_format_py . '<CR>'
    command! -buffer ClangFormat call s:WavemonFormat(0)
  elseif executable('clang-format')
    nnoremap <buffer> <silent> <C-K> :call <SID>WavemonFormatFallback(0)<CR>
    vnoremap <buffer> <silent> <C-K> :call <SID>WavemonFormatFallback(1)<CR>
    inoremap <buffer> <silent> <C-K> <C-O>:call <SID>WavemonFormatFallback(0)<CR>
    command! -buffer ClangFormat call s:WavemonFormatFallback(0)
  endif
endfunction

" Format the whole buffer (diff = 0) or only the changed lines (1).
function! s:WavemonFormat(diff) abort
  if !has('python3')
    call s:WavemonFormatFallback(0)
    return
  endif
  " clang-format.py tests whether these exist, not their values.
  if a:diff
    let l:formatdiff = 1
  else
    let l:lines = 'all'
  endif
  execute 'py3file ' . s:clang_format_py
endfunction

function! s:WavemonFormatFallback(range_mode) abort
  let l:view = winsaveview()
  if a:range_mode
    silent! '<,'>!clang-format
  else
    silent! %!clang-format
  endif
  call winrestview(l:view)
endfunction

function! s:WavemonFormatOnSave() abort
  if g:wavemon_format_on_save && s:clang_format_py !=# '' && filereadable(expand('%:p'))
        \ && s:WavemonFile(expand('%:p'))
    call s:WavemonFormat(1)
  endif
endfunction

" Only for C files in this directory (and below), except s:excluded.
function! s:WavemonFile(file) abort
  return stridx(a:file, s:dir . '/') == 0 && index(s:excluded, a:file) < 0
endfunction

function! s:WavemonFileType(file) abort
  if s:WavemonFile(a:file)
    call s:WavemonC()
  endif
endfunction

augroup wavemon
  autocmd!
  autocmd FileType c,cpp call s:WavemonFileType(expand('<afile>:p'))
  execute 'autocmd BufWritePre ' . fnameescape(s:dir) . '/*.[ch] call s:WavemonFormatOnSave()'
augroup END
