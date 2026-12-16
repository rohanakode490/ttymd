-- :Ttymd opens the current Markdown file in `ttymd`: in a tmux split when Neovim runs
-- inside tmux (images and math need the real terminal), otherwise in a Neovim terminal split.
--
--   vim.g.ttymd_cmd   program to run        (default "ttymd")
--   vim.g.ttymd_args  extra arguments       (default {}, e.g. { "--light" })
--   vim.g.ttymd_no_maps = 1  skip the <leader>mp mapping
if vim.g.loaded_ttymd then return end
vim.g.loaded_ttymd = 1

local function preview()
  local cmd = vim.g.ttymd_cmd or "ttymd"
  if vim.fn.executable(cmd) == 0 then
    return vim.notify(cmd .. " is not on your PATH; see the install steps in the README", vim.log.levels.ERROR)
  end
  local file = vim.api.nvim_buf_get_name(0)
  if file == "" then
    return vim.notify("Ttymd: save the buffer to a file first", vim.log.levels.ERROR)
  end
  if vim.bo.modified then vim.cmd("silent update") end

  -- one argument list, never a shell string: file names may hold spaces or quotes
  local argv = { cmd }
  vim.list_extend(argv, vim.g.ttymd_args or {})
  vim.list_extend(argv, { file })

  if vim.env.TMUX and vim.env.TMUX ~= "" then
    -- no -c: tmux expands it, and runs "#(...)" in a folder name. The file path is absolute.
    local tmux = { "tmux", "split-window", "-h" }
    for _, a in ipairs(argv) do
      table.insert(tmux, (a:gsub(";$", "\\;"))) -- else tmux ends the command there
    end
    local out = vim.fn.system(tmux)
    if vim.v.shell_error ~= 0 then vim.notify("Ttymd: " .. out, vim.log.levels.ERROR) end
  else
    vim.cmd("vnew") -- termopen takes over the current buffer, so give it an empty one
    vim.fn.termopen(argv)
    vim.cmd("startinsert")
  end
end

vim.api.nvim_create_user_command("Ttymd", preview, { desc = "Preview this Markdown file" })
vim.keymap.set("n", "<Plug>(Ttymd)", preview, { desc = "Preview this Markdown file" })
