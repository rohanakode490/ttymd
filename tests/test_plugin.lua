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
