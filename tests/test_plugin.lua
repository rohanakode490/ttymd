-- Run by ctest: nvim -u NONE -i NONE -l tests/test_plugin.lua
vim.opt.rtp:prepend(vim.fn.fnamemodify(debug.getinfo(1, "S").source:sub(2), ":p:h:h"))
vim.env.TMUX = nil -- the fallback without tmux: a Neovim terminal split
vim.g.ttymd_cmd = "true"
vim.cmd("runtime plugin/ttymd.lua")
vim.cmd("edit " .. vim.fn.tempname() .. ".md")
local document = vim.api.nvim_get_current_buf()
vim.cmd("Ttymd")
assert(vim.bo.buftype == "terminal", "no terminal was opened")
assert(vim.bo[document].buftype == "", "the Markdown buffer was turned into the terminal")
assert(vim.fn.bufwinnr(document) > 0, "the Markdown buffer is no longer on screen")

-- inside tmux: the folder's name must not reach an option that tmux expands (it runs "#(...)")
local dir = vim.fn.tempname()
vim.fn.mkdir(dir .. "/#(touch PWNED)", "p")
vim.fn.writefile({ "#!/bin/sh", 'printf "%s\\n" "$@" > "' .. dir .. '/args"' }, dir .. "/tmux")
vim.fn.setfperm(dir .. "/tmux", "rwx------")
vim.env.PATH = dir .. ":" .. vim.env.PATH
vim.env.TMUX = "fake"
local file = dir .. "/#(touch PWNED)/a.md"
vim.fn.writefile({ "# hi" }, file)
vim.cmd("only!")
vim.cmd("edit! " .. vim.fn.fnameescape(file))
vim.cmd("Ttymd")
local args = vim.fn.readfile(dir .. "/args")
local want = { "split-window", "-h", "true", vim.api.nvim_buf_get_name(0) }
assert(vim.deep_equal(args, want), "tmux was given: " .. vim.inspect(args))

-- tmux takes an argument's trailing ";" as the end of a command: escape it
local odd = dir .. "/notes;"
vim.fn.writefile({ "# hi" }, odd)
vim.cmd("edit! " .. vim.fn.fnameescape(odd))
vim.cmd("Ttymd")
args = vim.fn.readfile(dir .. "/args")
assert(args[#args] == vim.api.nvim_buf_get_name(0):gsub(";$", "\\;"), "tmux was given: " .. vim.inspect(args))
assert(args[#args]:sub(-2) == "\\;")
