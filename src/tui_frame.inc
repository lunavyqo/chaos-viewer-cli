std::string App::batch_summary() const {
    const auto current = batch_slot < batches.size() ? batches[batch_slot].size() : 0;
    if (batches.size() <= 1) {
        return std::to_string(current) + "/" + std::to_string(batch_max);
    }
    std::size_t total = 0;
    for (const auto& slot : batches) {
        total += slot.size();
    }
    return std::to_string(batch_slot + 1) + "/" + std::to_string(batches.size()) + " · " + std::to_string(current) + "/" + std::to_string(batch_max) + " (" +
           std::to_string(total) + " fn)";
}

std::optional<std::pair<std::size_t, std::size_t>> App::batch_at(const std::string& id) const {
    for (std::size_t batch = 0; batch < batches.size(); ++batch) {
        for (std::size_t pos = 0; pos < batches[batch].size(); ++pos) {
            if (batches[batch][pos] == id) {
                return std::make_pair(batch + 1, pos + 1);
            }
        }
    }
    return std::nullopt;
}

std::string App::frame(int rows, int cols) {
    using chaos::ui::Canvas;
    using chaos::ui::Palette;
    using chaos::ui::Rect;
    using chaos::ui::Tone;
    rebuild();
    Canvas canvas(rows, cols);
    const Tone paper{Palette::text, Palette::bg, false};
    const Tone muted{Palette::muted, Palette::bg, false};
    const Tone accent{Palette::accent, Palette::bg, true};
    const Tone border_tone{Palette::border, Palette::bg, false};
    canvas.fill(Rect{0, 0, cols, rows}, paper);

    const int header_h = db && screen != Screen::Setup ? 4 : 3;
    const int footer_h = 5;
    int body_h = rows - header_h - footer_h;
    if (body_h < 1) {
        body_h = 1;
    }
    const Rect header{0, 0, cols, std::min(header_h, rows)};
    const Rect footer{0, std::max(rows - footer_h, header.h), cols, std::min(footer_h, rows)};
    const Rect body{0, header.h, cols, std::max(0, footer.y - header.h)};

    auto project_label = [&]() {
        const std::string atlas = db ? db->project_name() : "lagoon";
        std::string conv = "default";
        if (projects.active_id) {
            if (const auto* profile = projects.get(*projects.active_id)) {
                conv = convention_label(profile->convention);
                if (*projects.active_id != atlas) {
                    return atlas + " [" + *projects.active_id + "/" + conv + "]";
                }
                return *projects.active_id + " [" + conv + "]";
            }
        }
        return atlas + " [" + conv + "]";
    };

    const Rect header_inner = canvas.box(header, "", border_tone, paper);
    if (!header_inner.empty()) {
        std::string title = " lagoon  ·  projects hub  ·  press ? for help";
        if (db && screen != Screen::Setup) {
            const char* mode = work == WorkMode::Match ? "MATCH" : "CPP";
            const std::string generated = db->generated_at.empty() ? "—" : db->generated_at;
            title = " lagoon  ·  " + project_label() + "  ·  mode:" + mode + "  ·  " + std::to_string(db->stats.matched_functions) + "/" +
                    std::to_string(db->stats.total_functions) + " fn (" + format_pct(db->stats.matched_functions, db->stats.total_functions) + "%)  ·  " +
                    std::to_string(db->stats.matched_bytes) + "/" + std::to_string(db->stats.total_bytes) + " B (" +
                    format_pct(db->stats.matched_bytes, db->stats.total_bytes) + "%)  ·  batch " + batch_summary() + "  ·  gen " + generated + "  ·  S-w · p";
        }
        canvas.row(header_inner.x, header_inner.y, header_inner.w, title, accent);
        if (db && screen != Screen::Setup && header_inner.h > 1) {
            canvas.row(header_inner.x, header_inner.y + 1, header_inner.w, "", paper);
            const char* pages[] = {"1 Overview", "2 Priorities", "3 Prompt", "4 Claims", "5 Tools"};
            const Screen pages_id[] = {Screen::Overview, Screen::Priorities, Screen::Prompt, Screen::Claims, Screen::Tools};
            int x = header_inner.x + 1;
            for (int index = 0; index < 5; ++index) {
                const bool active = screen == pages_id[index];
                const std::string label = active ? std::string("[") + pages[index] + "]" : std::string(" ") + pages[index] + " ";
                const Tone tone = active ? Tone{Palette::bg, Palette::accent, true} : muted;
                canvas.text(x, header_inner.y + 1, label, tone, header_inner.w - (x - header_inner.x));
                x += static_cast<int>(label.size()) + 1;
            }
        }
    }

    auto clamp_window = [](std::size_t sel, int& offset, std::size_t len, int height) {
        if (len == 0 || height <= 0) {
            offset = 0;
            return;
        }
        if (static_cast<int>(sel) < offset) {
            offset = static_cast<int>(sel);
        }
        if (static_cast<int>(sel) >= offset + height) {
            offset = static_cast<int>(sel) - height + 1;
        }
        const int max_offset = static_cast<int>(len) - height;
        if (offset > max_offset) {
            offset = std::max(0, max_offset);
        }
        if (offset < 0) {
            offset = 0;
        }
    };

    auto paint_lines = [&](Rect area, std::string_view title, const std::vector<std::pair<std::string, Tone>>& lines, std::size_t selected, int& offset, Tone frame) {
        const Rect inner = canvas.box(area, title, frame, paper);
        if (inner.empty()) {
            return;
        }
        clamp_window(selected, offset, lines.size(), inner.h);
        for (int row = 0; row < inner.h; ++row) {
            const std::size_t index = static_cast<std::size_t>(offset + row);
            if (index >= lines.size()) {
                canvas.row(inner.x, inner.y + row, inner.w, "", paper);
                continue;
            }
            canvas.row(inner.x, inner.y + row, inner.w, lines[index].first, lines[index].second);
        }
    };

    auto detail_of = [&](const ChaosFunction* function) {
        std::vector<std::string> lines;
        if (function == nullptr) {
            lines.emplace_back("No function selected. Move with j/k in the list above.");
            return lines;
        }
        const auto lock = locked.find(function->id);
        lines.push_back(function->name + "  [" + std::string(function->matched ? "MATCHED" : "UNMATCHED") + "]");
        lines.push_back("module " + function->module + "  addr 0x" + fmt::format("{:x}", function->addr) + "  size " + std::to_string(function->size) + "  id " +
                        function->id);
        lines.push_back(lock == locked.end() ? "unlocked" : "CLAIMED by " + lock->second);
        if (function->div) {
            lines.push_back("near-miss div=" + std::to_string(*function->div) + "  cat=" + function->cat.value_or(""));
        }
        if (function->sim) {
            lines.push_back("similarity " + fmt::format("{:.3f}", *function->sim) + "  sibling=" + function->sibling.value_or(""));
        }
        if (function->floor) {
            lines.push_back("floor: " + *function->floor);
        }
        if (function->author) {
            lines.push_back("author: " + *function->author);
        }
        Convention convention = Convention::Default;
        if (projects.active_id) {
            if (const auto* profile = projects.get(*projects.active_id)) {
                convention = profile->convention;
            }
        }
        for (const auto& line : Tracking::provenance_detail_lines(convention, *function)) {
            lines.push_back(line);
        }
        if (!attempt_log_loaded) {
            std::optional<std::filesystem::path> repo_path;
            if (local_repo) {
                repo_path = path_from_utf8(*local_repo);
            }
            attempt_log = AttemptLog::load_from_local_repo(repo_path ? &*repo_path : nullptr);
            attempt_log_loaded = true;
        }
        const auto tree = attempt_log ? attempt_log->format_tree_lines(function->id, 24) : std::vector<std::string>{};
        if (tree.empty()) {
            if (attempt_log && attempt_log->path) {
                lines.emplace_back("attempt tree: (no tries logged for this functionId)");
            } else if (local_repo) {
                lines.emplace_back("attempt tree: no config/match_attempts.jsonl under local_repo");
            } else {
                lines.emplace_back("attempt tree: set project local_repo to load match_attempts.jsonl");
            }
        } else {
            lines.emplace_back("");
            lines.insert(lines.end(), tree.begin(), tree.end());
        }
        std::optional<FunctionDetail> detail;
        if (cache) {
            if (!cache->is_module_loaded(function->module)) {
                (void)cache->ensure_module(client, function->module);
            }
            if (const auto loaded = cache->get_if_module_loaded(function->module, function->name)) {
                if (*loaded) {
                    detail = **loaded;
                }
            }
        }
        if (detail) {
            if (detail->callees) {
                lines.push_back("callees: " + join_strings(*detail->callees, ", "));
            }
            if (detail->called_by) {
                lines.push_back("called by: " + join_strings(*detail->called_by, ", "));
            }
            if (detail->draft) {
                lines.emplace_back("");
                lines.push_back("draft (div=" + (detail->draft_div ? std::to_string(*detail->draft_div) : std::string("?")) + "):");
                std::size_t start = 0;
                const std::string& draft = *detail->draft;
                while (start <= draft.size()) {
                    const auto end = draft.find('\n', start);
                    lines.push_back(draft.substr(start, end == std::string::npos ? std::string::npos : end - start));
                    if (end == std::string::npos) {
                        break;
                    }
                    start = end + 1;
                }
            }
            if (detail->disasm && !detail->disasm->empty()) {
                lines.emplace_back("");
                lines.push_back("disasm (" + std::to_string(detail->disasm->size()) + " lines):");
                lines.insert(lines.end(), detail->disasm->begin(), detail->disasm->end());
            }
            if (detail->pool && !detail->pool->empty()) {
                lines.emplace_back("");
                lines.push_back("pool (" + std::to_string(detail->pool->size()) + " entries):");
                for (const auto& entry : *detail->pool) {
                    lines.push_back("  " + entry);
                }
            }
        } else {
            lines.emplace_back("");
            lines.emplace_back("(no detail chunk for this function)");
        }
        return lines;
    };

    auto detail_footer = [&](const ChaosFunction* function) {
        if (function == nullptr) {
            return std::string(" select a function above · b adds to batch ");
        }
        if (const auto at = batch_at(function->id)) {
            const auto slot_len = at->first > 0 && at->first <= batches.size() ? batches[at->first - 1].size() : 0;
            return " BATCHED [" + std::to_string(at->first) + ":" + std::to_string(at->second) + "]  ·  batch " + std::to_string(at->first) + "/" +
                   std::to_string(batches.size()) + "  ·  " + std::to_string(at->second) + "/" + std::to_string(slot_len) + "  ·  b remove  ·  S-b clear-all ";
        }
        const auto lock = locked.find(function->id);
        if (lock != locked.end()) {
            const std::string handle = session ? session->handle : std::string();
            if (!lock_is_mine(lock->second, handle.empty() ? nullptr : &handle)) {
                return " LOCKED by " + lock->second + "  ·  cannot batch others' claims  ·  pick free work ";
            }
        }
        std::size_t total = 0;
        for (const auto& slot : batches) {
            total += slot.size();
        }
        if (total == 0) {
            return " not in batch  ·  b to add (" + batch_summary() + ")  ·  Prompt uses active batch only ";
        }
        return " not in batch  ·  b to add (" + batch_summary() + ")  ·  ,/. switch  ·  S-b clear-all ";
    };

    auto paint_detail = [&](Rect area) {
        const ChaosFunction* function = selected();
        const bool batched = function && batch_at(function->id).has_value();
        const Tone frame = batched ? Tone{Palette::batch, Palette::bg, false} : border_tone;
        const auto lines = detail_of(function);
        const Rect inner = canvas.box(area, "", frame, paper);
        if (inner.empty()) {
            return;
        }
        const int footer_row = inner.h >= 2 ? 1 : 0;
        const int view = std::max(1, inner.h - footer_row);
        const int max_scroll = std::max(0, static_cast<int>(lines.size()) - view);
        if (detail_scroll > max_scroll) {
            detail_scroll = max_scroll;
        }
        const std::string title = function == nullptr ? " Detail "
                                                      : " Detail  ·  lines " + std::to_string(detail_scroll + 1) + "–" +
                                                            std::to_string(std::min(detail_scroll + view, static_cast<int>(lines.size()))) + "/" +
                                                            std::to_string(lines.size()) + "  ·  pgup/pgdn · [ ] ";
        canvas.text(area.x + 1, area.y, title, Tone{Palette::text, Palette::bg, false}, std::max(0, area.w - 2));
        for (int row = 0; row < view && row < inner.h; ++row) {
            const std::size_t index = static_cast<std::size_t>(detail_scroll + row);
            const Tone tone = function == nullptr ? muted : paper;
            canvas.row(inner.x, inner.y + row, inner.w, index < lines.size() ? lines[index] : std::string(), tone);
        }
        if (footer_row > 0) {
            const Tone foot{batched ? Palette::batch : Palette::muted, Palette::panel, true};
            canvas.row(inner.x, inner.y + inner.h - 1, inner.w, detail_footer(function), foot);
        }
    };

    if (!body.empty() && screen == Screen::Setup) {
        std::string title = " Projects  ·  active: " + (projects.active_id ? *projects.active_id : std::string("(none)")) + "  ·  p anytime ";
        if (delete_confirm && project_sel < projects.projects.size()) {
            title = " Delete '" + projects.projects[project_sel].id + "'?  y confirm · n/esc cancel ";
        } else if (repo_edit) {
            title = " Local decomp path: " + edit + "_ ";
        }
        const Rect inner = canvas.box(body, title, border_tone, paper);
        if (!inner.empty()) {
            const auto parts = chaos::ui::split_vertical(inner, {-1, 3});
            const Rect list_area = parts.empty() ? inner : parts[0];
            const Rect list_inner = canvas.box(list_area, setup_focus_list ? " Saved projects  [focused]  j/k enter v=convention r=path d " : " Saved projects ",
                                               border_tone, paper);
            if (projects.projects.empty()) {
                canvas.text(list_inner.x, list_inner.y, "  (none yet — type a source below, enter to load, s to save)", muted, list_inner.w);
            }
            for (std::size_t index = 0; index < projects.projects.size() && static_cast<int>(index) < list_inner.h; ++index) {
                const auto& profile = projects.projects[index];
                const bool selected = index == project_sel;
                const bool active = projects.active_id && *projects.active_id == profile.id;
                const Tone tone = selected ? Tone{Palette::accent, Palette::panel, true} : paper;
                const std::string local = profile.local_repo ? "  · local:" + *profile.local_repo : "  · local:(unset)";
                const std::string line = std::string(selected ? "› " : "  ") + (active ? "* " : "  ") + profile.id + "  [" + convention_label(profile.convention) +
                                         "]  " + profile.source + local;
                canvas.row(list_inner.x, list_inner.y + static_cast<int>(index), list_inner.w, line, tone);
            }
            if (parts.size() > 1) {
                const std::string help_line = delete_confirm ? "y = permanently remove this saved profile · n or esc = keep it"
                                                              : repo_edit ? "Type a path · enter save · empty + enter clears · esc cancel"
                                                                           : "j/k list · enter load · v convention · r local path · Shift+s save · d delete · q quit";
                canvas.text(parts[1].x, parts[1].y, help_line, muted, parts[1].w);
            }
            if (!projects.load_error.empty()) {
                canvas.text(inner.x, inner.y, projects.load_error, Tone{Palette::error, Palette::bg, true}, inner.w);
            }
        }
    } else if (!body.empty() && screen == Screen::Overview && db) {
        const auto panes = chaos::ui::split_vertical_percent(body, 55);
        const auto columns = panes.empty() ? std::vector<Rect>{} : chaos::ui::split_horizontal_percent(panes[0], 28);
        std::vector<std::pair<std::string, Tone>> modules;
        for (std::size_t index = 0; index < module_names.size(); ++index) {
            const bool selected = index == module_sel;
            const auto& agg = module_aggs[index];
            const bool done = agg.total > 0 && agg.matched == agg.total;
            Tone tone = paper;
            if (selected) {
                tone = Tone{Palette::accent, Palette::panel, true};
            } else if (done) {
                tone = Tone{Palette::matched, Palette::bg, false};
            }
            modules.emplace_back(std::string(selected ? "› " : "  ") + module_names[index] + "  " + std::to_string(agg.matched) + "/" + std::to_string(agg.total),
                                 tone);
        }
        const std::string mod_title = work == WorkMode::CppMigrate ? std::string(" Modules  [CPP layout-free · ") + module_sort_short(module_sort) + " · s/h/l · S-w] "
                                                                    : std::string(" Modules  (") +
                                                                          (match_filter == MatchFilter::Matched     ? "matches · "
                                                                           : match_filter == MatchFilter::Unmatched ? "unmatched · "
                                                                                                                    : "all · ") +
                                                                          module_sort_short(module_sort) + " · s/h/l · S-w mode) ";
        int module_offset = 0;
        if (!columns.empty()) {
            paint_lines(columns[0], mod_title, modules, module_sel, module_offset, border_tone);
        }
        std::vector<std::pair<std::string, Tone>> functions;
        for (std::size_t index = 0; index < visible.size(); ++index) {
            const auto* function = db->find_by_id(visible[index]);
            if (function == nullptr) {
                continue;
            }
            const bool selected = index == list_sel;
            const auto lock = locked.find(function->id);
            const char* badge = function->matched ? "M" : lock != locked.end() ? "L" : function->div ? "N" : "U";
            const int badge_fg = function->matched ? Palette::matched : lock != locked.end() ? Palette::claim : function->div ? Palette::key : Palette::unmatched;
            const auto member = batch_at(function->id);
            std::string badge_text = std::string(selected ? "› " : "  ") + "[" + badge + "] ";
            if (member) {
                badge_text += batches.size() <= 1 ? "[B" + std::to_string(member->second) + "] " : "[" + std::to_string(member->first) + ":" + std::to_string(member->second) + "] ";
            }
            badge_text += function->name + "  0x" + fmt::format("{:x}", function->addr) + "  " + std::to_string(function->size) + "B";
            Tone tone = paper;
            if (selected) {
                tone = Tone{Palette::accent, Palette::panel, true};
            } else if (member) {
                tone = Tone{Palette::batch, Palette::bg, true};
            }
            (void)badge_fg;
            functions.emplace_back(std::move(badge_text), tone);
        }
        std::size_t batched_here = 0;
        if (module_sel < module_names.size()) {
            for (const auto& slot : batches) {
                for (const auto& id : slot) {
                    const auto* function = db->find_by_id(id);
                    if (function != nullptr && function->module == module_names[module_sel]) {
                        ++batched_here;
                    }
                }
            }
        }
        const std::string filter = work == WorkMode::CppMigrate ? "layout-free"
                                   : match_filter == MatchFilter::Matched     ? "matched"
                                   : match_filter == MatchFilter::Unmatched   ? "unmatched"
                                                                              : "all";
        const std::string fn_title = " Functions (" + std::to_string(visible.size()) + ") · [" + std::string(work == WorkMode::Match ? "MATCH" : "CPP") + "] " + filter +
                                     " · batch " + batch_summary() + " (" + std::to_string(batched_here) + " here) · S-w · b · ,/. ";
        if (columns.size() > 1) {
            paint_lines(columns[1], fn_title, functions, list_sel, list_scroll, border_tone);
        }
        if (panes.size() > 1) {
            paint_detail(panes[1]);
        }
    } else if (!body.empty() && screen == Screen::Priorities && db) {
        const auto panes = chaos::ui::split_vertical_percent(body, 55);
        std::vector<std::pair<std::string, Tone>> lines;
        for (std::size_t index = 0; index < visible.size(); ++index) {
            const auto* function = db->find_by_id(visible[index]);
            if (function == nullptr) {
                continue;
            }
            const bool selected = index == list_sel;
            const auto member = batch_at(function->id);
            std::string extra;
            if (work == WorkMode::CppMigrate) {
                extra = std::to_string(function->size) + "B · migrate";
            } else if (priority == PriorityMode::Nearly) {
                extra = "div=" + std::to_string(function->div.value_or(0));
            } else if (priority == PriorityMode::Scaffolded) {
                extra = "sim=" + fmt::format("{:.2f}", function->sim.value_or(0.0));
            } else {
                extra = std::to_string(function->size) + "B";
            }
            std::string line = std::string(selected ? "› " : "  ");
            if (member) {
                line += batches.size() <= 1 ? "[B" + std::to_string(member->second) + "] " : "[" + std::to_string(member->first) + ":" + std::to_string(member->second) + "] ";
            }
            line += function->module + "  " + function->name + "  0x" + fmt::format("{:x}", function->addr) + "  " + extra;
            Tone tone = selected ? Tone{Palette::accent, Palette::panel, true} : member ? Tone{Palette::batch, Palette::bg, true} : paper;
            lines.emplace_back(std::move(line), tone);
        }
        const std::string title = work == WorkMode::CppMigrate
                                      ? " C++ migrate · " + std::string(cpp_migrate_sort_label(cpp_sort)) + "  ·  " + std::to_string(visible.size()) + " rows  ·  batch " +
                                            batch_summary() + "  ·  n sort · S-w · enter · b · pgup "
                                      : " " + std::string(priority_mode_label(priority)) + "  ·  " + std::to_string(visible.size()) + " rows  ·  batch " + batch_summary() +
                                            "  ·  n cycle · S-w mode · enter · b · pgup ";
        if (!panes.empty()) {
            paint_lines(panes[0], title, lines, list_sel, list_scroll, border_tone);
        }
        if (panes.size() > 1) {
            paint_detail(panes[1]);
        }
    } else if (!body.empty() && screen == Screen::Prompt) {
        const bool active_empty = batch_slot >= batches.size() || batches[batch_slot].empty();
        std::string roster = active_empty ? "batch empty — press b on Overview or Priorities · overflow past 16 opens batch 2+" : std::string();
        if (!active_empty && db) {
            const auto& ids = batches[batch_slot];
            for (std::size_t index = 0; index < ids.size(); ++index) {
                const auto* function = db->find_by_id(ids[index]);
                if (function == nullptr) {
                    continue;
                }
                if (!roster.empty()) {
                    roster += "  ·  ";
                }
                roster += batches.size() <= 1 ? "[B" + std::to_string(index + 1) + "] " + function->name
                                              : "[" + std::to_string(batch_slot + 1) + ":" + std::to_string(index + 1) + "] " + function->name;
            }
        }
        const std::string add_bit = !quick || trim_copy(*quick).empty() ? "add:off" : "add:on";
        const std::string title = " Prompt  ·  " + templates.default_id() + "  ·  batch " + batch_summary() + "  ·  " + templates.provenance_model() + "/" +
                                  templates.provenance_reasoning() + " " + templates.provenance_harness() + "  ·  drafts:" + std::string(near_miss ? "on" : "off") +
                                  "  decompiler:" + std::string(ghidra ? "on" : "off") + "  ·  " + add_bit + "  ·  a note · ,/. · + · g · c ";
        const Tone frame = active_empty ? border_tone : Tone{Palette::batch, Palette::bg, false};
        const Rect inner = canvas.box(body, title, frame, paper);
        if (!inner.empty()) {
            canvas.row(inner.x, inner.y, inner.w, roster, active_empty ? muted : Tone{Palette::batch, Palette::bg, true});
            if (inner.h > 1) {
                canvas.row(inner.x, inner.y + 1, inner.w, "", paper);
            }
            std::vector<std::string> prompt_lines;
            std::size_t start = 0;
            while (start <= prompt_text.size()) {
                const auto end = prompt_text.find('\n', start);
                prompt_lines.push_back(prompt_text.substr(start, end == std::string::npos ? std::string::npos : end - start));
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            const int view = std::max(0, inner.h - 2);
            if (prompt_scroll > static_cast<int>(prompt_lines.size())) {
                prompt_scroll = static_cast<int>(prompt_lines.size());
            }
            for (int row = 0; row < view; ++row) {
                const std::size_t index = static_cast<std::size_t>(prompt_scroll + row);
                canvas.row(inner.x, inner.y + 2 + row, inner.w, index < prompt_lines.size() ? prompt_lines[index] : std::string(), paper);
            }
        }
    } else if (!body.empty() && screen == Screen::Claims) {
        const std::string api = db && db->project && db->project->claims_api ? *db->project->claims_api : "(no claimsApi)";
        const Tone frame = session ? Tone{Palette::claim, Palette::bg, false} : border_tone;
        const Rect inner = canvas.box(body, " Claims  ·  live locks + try-lock  ·  i sign-in · L claim · A all batches ", frame, paper);
        std::vector<std::string> lines;
        lines.push_back("coordinator: " + api);
        lines.push_back("session:     " + (session ? session->handle : std::string("none")));
        lines.push_back("status:      " + claims_status);
        lines.push_back("locked now:  " + std::to_string(locked.size()) + " functions");
        lines.emplace_back("");
        lines.emplace_back("Keys: i sign-in · o sign-out · L claim selected · A claim ALL batches · y renew · x release · r refresh");
        lines.emplace_back("");
        for (const auto& [id, handle] : locked) {
            lines.push_back("  " + handle + "  " + id);
        }
        for (int row = 0; row < inner.h; ++row) {
            canvas.row(inner.x, inner.y + row, inner.w, static_cast<std::size_t>(row) < lines.size() ? lines[static_cast<std::size_t>(row)] : std::string(), paper);
        }
    } else if (!body.empty() && screen == Screen::Tools) {
        const auto indices = filtered_tool_indices(tools_filter == ToolsFilter::All ? nullptr : &tool_category);
        const auto& cards = tool_cards();
        const std::string filter = tools_filter == ToolsFilter::All ? "all" : tool_category_label(tool_category);
        const Rect inner = canvas.box(body, " Tools  ·  " + filter + "  ·  n filter  ·  * in local_repo ", border_tone, paper);
        if (!inner.empty()) {
            const std::string repo_line = local_repo ? "local_repo: " + *local_repo : "local_repo: (not set — project hub r · cards still show catalog)";
            canvas.row(inner.x, inner.y, inner.w, repo_line, muted);
            if (indices.empty()) {
                canvas.text(inner.x, inner.y + 1, "No tools in this filter.", muted, inner.w);
            } else {
                if (tool_sel >= indices.size()) {
                    tool_sel = indices.size() - 1;
                }
                constexpr int card_h = 7;
                const int rows_fit = std::max(1, (inner.h - 1) / card_h);
                const int total_rows = static_cast<int>((indices.size() + 1) / 2);
                int row_off = static_cast<int>(tool_sel / 2);
                if (row_off > total_rows - rows_fit) {
                    row_off = std::max(0, total_rows - rows_fit);
                }
                if (static_cast<int>(tool_sel / 2) < row_off) {
                    row_off = static_cast<int>(tool_sel / 2);
                }
                const Rect grid{inner.x, inner.y + 1, inner.w, std::max(0, inner.h - 1)};
                for (int row = 0; row < rows_fit; ++row) {
                    for (int col = 0; col < 2; ++col) {
                        const std::size_t visible_index = static_cast<std::size_t>((row_off + row) * 2 + col);
                        if (visible_index >= indices.size()) {
                            continue;
                        }
                        const auto& card = cards[indices[visible_index]];
                        const bool selected = visible_index == tool_sel;
                        std::optional<std::filesystem::path> repo_path;
                        if (local_repo) {
                            repo_path = path_from_utf8(*local_repo);
                        }
                        const bool present = repo_path && tool_present(*repo_path, card);
                        const Tone frame = selected ? Tone{Palette::accent, Palette::bg, false} : present ? Tone{Palette::matched, Palette::bg, false} : border_tone;
                        const int card_w = grid.w / 2;
                        const Rect card_area{grid.x + col * card_w, grid.y + row * card_h, col == 0 ? card_w : grid.w - card_w, card_h};
                        const std::string card_title = std::string(present ? " * " : "   ") + card.name + " · " + tool_category_label(card.category) + " ";
                        const Rect card_inner = canvas.box(card_area, card_title, frame, Tone{Palette::text, Palette::panel, false});
                        const Tone body_tone{selected ? Palette::text : Palette::text, Palette::panel, selected};
                        canvas.row(card_inner.x, card_inner.y, card_inner.w, card.summary, body_tone);
                        if (card_inner.h > 1) {
                            canvas.row(card_inner.x, card_inner.y + 1, card_inner.w, std::string("changes: ") + card.changes, Tone{Palette::muted, Palette::panel, false});
                        }
                        if (card_inner.h > 2) {
                            std::string found = card.detect0 != nullptr ? card.detect0 : "—";
                            if (repo_path) {
                                if (const auto path = tool_found_path(*repo_path, card)) {
                                    found = path_to_utf8(*path);
                                }
                            }
                            canvas.row(card_inner.x, card_inner.y + 2, card_inner.w, (present ? "present  " : "missing  ") + found,
                                       Tone{present ? Palette::matched : Palette::muted, Palette::panel, false});
                        }
                    }
                }
            }
        }
    } else if (!body.empty()) {
        canvas.text(body.x + 1, body.y + 1, db ? "No functions in this view" : "Load a project with p", muted, body.w - 2);
    }

    const Rect foot_inner = canvas.box(footer, " controls ", border_tone, Tone{Palette::text, Palette::panel, false});
    auto paint_status = [&](int y) {
        const bool bad = !status.empty() && status.find("fail") != std::string::npos;
        canvas.row(foot_inner.x, y, foot_inner.w, searching ? "search · " + search + "_  ·  " + std::to_string(visible.size()) + " matches" : status,
                   Tone{bad ? Palette::error : Palette::text, Palette::panel, bad});
    };
    if (!foot_inner.empty()) {
        paint_status(foot_inner.y);
        struct Hint {
            const char* key;
            const char* action;
        };
        std::vector<Hint> global;
        std::vector<Hint> context;
        if (agent_picker) {
            global = {{"j/k", "select agent"}, {"enter", "launch"}, {"d", "set default"}, {"esc", "close"}};
        } else if (model_picker) {
            global = {{"j/k", "select model"}, {"enter", "use model"}, {"esc", "close"}};
        } else if (screen == Screen::Setup) {
            global = {{"j/k", "list"}, {"enter", "load"}, {"v", "convention"}, {"r", "local repo"}, {"S-s", "save profile"}, {"d", "delete"}, {"q", "quit"}};
        } else if (searching) {
            global = {{"type", "filter"}, {"enter", "apply"}, {"esc", "cancel search"}};
        } else {
            global = {{"tab/1-5", "screens"}, {"p", "projects"}, {"u", "update progress"}, {"?", "help"}, {"q", "quit"}};
            if (screen == Screen::Overview) {
                context = {{"j/k", "fn"}, {"h/l", "mod"}, {"S-w", "mode"}, {"m/s", "filter/sort"}, {"/", "search"}, {"b", "batch"}, {",/.+", "slots"}, {"S-b", "clear-all"}};
            } else if (screen == Screen::Priorities) {
                context = {{"j/k", "move"}, {"S-w", "mode"}, {"n", "list"}, {"enter", "overview"}, {"b", "batch"}, {",/.+", "slots"}, {"S-b", "clear-all"}, {"pgup", "detail"}};
            } else if (screen == Screen::Prompt) {
                context = {{"j/k", "scroll"}, {"a", "add note"}, {"t", "template"}, {"m", "model"}, {"d/h", "drafts"}, {"c", "copy"}, {"g", "launch"}, {"S-g", "agents"}};
            } else if (screen == Screen::Claims) {
                context = {{"i/o", "sign in/out"}, {"L", "claim sel"}, {"A", "claim all"}, {"y/x", "renew/release"}, {"r", "refresh"}};
            } else if (screen == Screen::Tools) {
                context = {{"j/k", "cards"}, {"h/l", "column"}, {"n", "filter"}, {"r", "rescan"}};
            }
        }
        auto paint_hints = [&](int y, const std::vector<Hint>& hints) {
            int used = 0;
            for (std::size_t index = 0; index < hints.size(); ++index) {
                const std::string key = hints[index].key;
                const std::string action = hints[index].action;
                const int sep = index == 0 ? 0 : 2;
                const int piece = sep + static_cast<int>(key.size()) + 1 + static_cast<int>(action.size());
                if (used + piece > foot_inner.w) {
                    canvas.text(foot_inner.x + used, y, "  …?", muted, foot_inner.w - used);
                    break;
                }
                if (sep > 0) {
                    canvas.text(foot_inner.x + used, y, "  ", Tone{Palette::text, Palette::panel, false}, foot_inner.w - used);
                    used += sep;
                }
                canvas.text(foot_inner.x + used, y, key, Tone{Palette::key, Palette::panel, true}, foot_inner.w - used);
                used += static_cast<int>(key.size());
                canvas.text(foot_inner.x + used, y, " " + action, Tone{Palette::text, Palette::panel, false}, foot_inner.w - used);
                used += 1 + static_cast<int>(action.size());
            }
        };
        if (foot_inner.h > 1) {
            paint_hints(foot_inner.y + 1, global);
        }
        if (foot_inner.h > 2) {
            if (context.empty()) {
                canvas.row(foot_inner.x, foot_inner.y + 2, foot_inner.w, "this screen · (see ? for full map)", muted);
            } else {
                paint_hints(foot_inner.y + 2, context);
            }
        }
    }

    auto overlay = [&](std::string_view title, const std::vector<std::string>& lines, std::size_t selected) {
        const int w = std::min(78, std::max(20, cols - 8));
        const int h = std::min(28, std::max(6, rows - 4));
        const Rect area{(cols - w) / 2, (rows - h) / 2, w, h};
        const Rect inner = canvas.box(area, title, Tone{Palette::accent, Palette::bg, false}, Tone{Palette::text, Palette::panel, false});
        for (int row = 0; row < inner.h; ++row) {
            const std::size_t index = static_cast<std::size_t>(row);
            if (index >= lines.size()) {
                break;
            }
            const bool on = index == selected;
            canvas.row(inner.x, inner.y + row, inner.w, lines[index], on ? accent : Tone{Palette::text, Palette::panel, false});
        }
    };
    if (agent_picker) {
        std::vector<std::string> lines;
        for (std::size_t index = 0; index < agent_kind_count; ++index) {
            lines.push_back(std::string(index == agent_sel ? "› " : "  ") + agent_label(agent_kinds[index]));
        }
        overlay(" agents  ·  j/k enter · d default · esc ", lines, agent_sel);
    }
    if (model_picker) {
        std::vector<std::string> lines;
        const std::size_t start = model_sel > 8 ? model_sel - 8 : 0;
        for (std::size_t index = start; index < provenance_model_count && index < start + 16; ++index) {
            lines.push_back(std::string(index == model_sel ? "› " : "  ") + provenance_models[index].label + "  " + provenance_models[index].slug);
        }
        overlay(" model  ·  j/k enter · esc ", lines, model_sel > 8 ? 8 : model_sel);
    }
    if (help) {
        const char* help_lines[] = {
            "lagoon — keyboard reference",
            "",
            "GLOBAL",
            "  ?           toggle this help",
            "  q           quit",
            "  tab / S-tab next / previous screen",
            "  1 2 3 4 5   Overview · Priorities · Prompt · Claims · Tools",
            "  p           projects hub",
            "  u           update the atlas",
            "  b           add/remove the selected function (max 16 per batch)",
            "  , / .       previous / next batch slot",
            "  +           new empty batch",
            "  Shift+b     clear every batch",
            "  c           copy the active batch prompt",
            "  Shift+w     Match ↔ C++ migrate",
            "",
            "OVERVIEW",
            "  h/l         modules     j/k functions",
            "  m           match filter     s module sort     / search",
            "  pgup/pgdn   scroll the detail pane     [ / ] one line",
            "",
            "PRIORITIES",
            "  n           cycle the list     enter jump back to that function",
            "",
            "PROMPT",
            "  j/k         scroll     t template     m model     g launch     S-g agents",
        };
        std::vector<std::string> lines;
        for (const char* line : help_lines) {
            lines.emplace_back(line);
        }
        overlay(" help  ·  ? or esc to close ", lines, static_cast<std::size_t>(-1));
    }
    return canvas.ansi();
}
