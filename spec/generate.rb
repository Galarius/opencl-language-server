# frozen_string_literal: true

# Writes the table of built-in functions of the OpenCL C specification as C++ data.
#
#   bundle exec ruby generate.rb <spec sources> <output>

require "asciidoctor"
require "cgi"
require "set"
require "tmpdir"

# Whatever the locale of the machine is
Encoding.default_external = Encoding::UTF_8

# What the names with a placeholder stand for
VECTOR_SIZES = %w[2 3 4 8 16].freeze
OPERATIONS = %w[add min max].freeze
ATOMIC_KEYS = %w[add sub or xor and min max].freeze

# Operators that are only described in text, by the id of their section. Their names, such
# as "as_float4", are matched by the lookup.
PROSE_ONLY = {
  "reinterpreting-types-using-as_type-and-as_typen" => ["as_type", "destType as_type(sourceType)"]
}.freeze

# The spec is laid out differently if far fewer functions are found
MINIMUM_NAMES = 300

# Khronos's build generates these, they only give names to themselves
GENERATED_DICTIONARIES = /(api|ext)-dictionary|(function|feature)-dictionary/.freeze

# Sentences that only announce a function table, which is not part of the notes
TABLE_ANNOUNCEMENTS = Regexp.union(
  /\AThe following table describes .*\.\z/m,
  /\AThe [\w -]+ table describes .*\.\z/m,
  /\AThe OpenCL C programming language implements the following .*\.\z/m,
  /\AThe following built-in function calls .*\.\z/m
)

# Characters of the text that markdown would take as its own
MARKDOWN_SPECIAL = /[\\`*_\[\]<>#|~]/.freeze

# Stays between parentheses until the text is taken, and is removed there
WORD_JOINER = "&#8288;"

# MSVC limits a string literal to 16380 characters before adjacent ones are joined
# (error C2026)
LITERAL_CHUNK = 2000

# The notes are the paragraphs of the reference page that the function belongs to
Entry = Struct.new(:prototypes, :description, :anchor, :notes)

# The attributes that switch on the text about extensions, as in Khronos's unified specification
def extensions(root)
  File.read(File.join(root, "OpenCL_C.txt")).scan(/^ifn?def::([\w,+]+)\[/).flatten
      .flat_map { |names| names.split(/[,+]/) }.grep(/\Acl_/).uniq.to_h { |name| [name, ""] }
end

def load_spec(root, generated)
  require File.join(root, "config/spec-macros.rb")
  File.write(File.join(generated, "specattribs.adoc"), "")
  folders = { "apispec" => "api", "config" => "config", "cspec" => "c", "images" => "images" }
  attributes = folders.transform_values { |folder| File.join(root, folder) }.merge("generated" => generated)
  attributes.merge!(extensions(root))
  logger = Asciidoctor::MemoryLogger.new
  Asciidoctor::LoggerManager.logger = logger
  # "((x))" is an entry of an index to AsciiDoctor, which drops the parentheses of formulas
  source = File.read(File.join(root, "OpenCL_C.txt")).gsub(/\((?=\()/, "(#{WORD_JOINER}")
  # " +" at the end of a line is a line break, also where it is the operator of "(_src_ +"
  source = source.gsub(/(\(_\w+_ \+)\n/, '\1 ')
  document = Asciidoctor.load(source, safe: :unsafe, base_dir: root, attributes: attributes)
  # Attributes that are defined in the body take effect while it's converted
  document.convert

  errors = logger.messages.select { |message| %i[ERROR FATAL].include?(message[:severity]) }
  errors = errors.map { |message| message[:message].to_s }.grep_v(GENERATED_DICTIONARIES)
  abort("Cannot read the specification:\n#{errors.join("\n")}") unless errors.empty?
  document
end

# Text of inline HTML, with the names of the dictionaries that are not generated
def plain(html)
  text = html.gsub(%r{<sup class="footnote.*?</sup>}m, "")
  # Powers would become part of the number without their sign
  text = text.gsub(%r{<sup>(.*?)</sup>}m, '^\1')
  text = text.gsub(%r{<sub>(.*?)</sub>}m, '_\1')
  text = text.gsub(/<[^>]+>/, "")
  # Code is escaped twice, so that the joiner of the index entries stays as written
  text = CGI.unescapeHTML(text).gsub(WORD_JOINER, "")
  # Zero width spaces and word joiners
  text = text.delete("\u200b\u2060")
  text = text.gsub(/\{(opencl_c_\w+)\}/, '__\1')
  text.gsub(/\{(\w+?)(_EXT)?\}/, '\1')
end

# Inline HTML as markdown: code and emphasis stay, anything else is escaped
def markdown(html)
  text = html.gsub(%r{<sup class="footnote.*?</sup>}m, "")
  text.split(%r{(<code\b[^>]*>.*?</code>)}m).map do |part|
    next "`#{plain(part)}`" if part.start_with?("<code")

    # The marks must not be escaped with the text
    marked = part.gsub(%r{</?strong\b[^>]*>}, "\u0002").gsub(%r{</?em\b[^>]*>}, "\u0001")
    plain(marked).gsub(MARKDOWN_SPECIAL) { |c| "\\#{c}" }.gsub("\u0002", "**").gsub("\u0001", "*")
  end.join
end

def paragraphs(html)
  html.split(/\n\s*\n/).map { |part| markdown(part).split.join(" ") }.reject(&:empty?)
end

def markdown_table(table)
  rows = (table.rows.head + table.rows.body).map do |row|
    cells = row.map { |cell| cell_description(cell).join(" ").split.join(" ").gsub(/(?<!\\)\|/) { "\\|" } }
    "| #{cells.join(' | ')} |"
  end
  rows.insert(1, "|#{' --- |' * table.columns.size}")
  rows.join("\n")
end

# Text of the blocks of a cell that is written as a document of its own
def block_paragraphs(block)
  case block.context
  when :paragraph, :admonition
    block.blocks.empty? ? paragraphs(block.content) : block.blocks.flat_map { |b| block_paragraphs(b) }
  when :ulist, :olist
    block.items.flat_map do |item|
      ["- #{markdown(item.text).split.join(' ')}"] + item.blocks.flat_map { |b| block_paragraphs(b) }
    end
  when :dlist
    block.items.flat_map do |terms, item|
      ["- #{terms.map { |term| markdown(term.text) }.join(', ')}: #{markdown(item&.text.to_s).split.join(' ')}"]
    end
  when :table
    [markdown_table(block)]
  when :listing, :literal
    ["```opencl\n#{plain(block.content)}\n```"]
  else
    block.blocks.flat_map { |b| block_paragraphs(b) }
  end
end

# A cell is either a string of inline HTML, or a document of its own
def cell_blocks(cell)
  cell.style == :asciidoc ? cell.inner_document.blocks : []
end

def cell_html(cell)
  cell.style == :asciidoc ? cell_blocks(cell).map(&:content).join("\n\n") : cell.text
end

def cell_description(cell)
  cell.style == :asciidoc ? cell_blocks(cell).flat_map { |b| block_paragraphs(b) } : paragraphs(cell.text)
end

def unbalanced?(text)
  text.count("(") > text.count(")")
end

# A prototype per line, with the notes between them as comments. Long ones are wrapped.
def table_prototypes(html)
  lines = []
  # A break may be missing before the next prototype
  html.gsub(/\)\s*\n(?=\s*\S+\s+<strong>)/, ")<br>").split(/<br>|\n\s*\n/).each do |part|
    line = plain(part).split.join(" ")
    next if line.empty?

    if lines.any? && unbalanced?(lines.last)
      lines.last << " " << line
    else
      lines << (part.include?("<strong>") ? +line : "// #{line}")
    end
  end
  lines.map { |line| line.delete_suffix(";") }.join("\n").gsub(/\(\s+/, "(")
end

# "vload<n>" stands for "vload2", "vload3" and so on
def expand(name)
  case name
  when /<n>/ then VECTOR_SIZES.map { |size| name.sub("<n>", size) }
  when /<op>/ then OPERATIONS.map { |operation| name.sub("<op>", operation) }
  when /\Aatomic_fetch_key/ then ATOMIC_KEYS.map { |key| name.sub("key", key) }
  else [name]
  end
end

# The lines that declare a function, each group with the note above it
def own_prototypes(prototypes, written)
  declaration = /\b#{Regexp.escape(written)}\s*\(/
  groups = prototypes.split("\n").slice_when { |a, b| !a.start_with?("//") && b.start_with?("//") }
  groups.flat_map do |group|
    notes, lines = group.partition { |line| line.start_with?("//") }
    own = lines.grep(declaration)
    own.empty? ? [] : notes + own
  end.join("\n")
end

# Adds the entry under every name that the template stands for, and returns the names
def add_entry(entries, template, entry)
  # "vload<n>" is written as "vloadn"
  written = template.sub("<n>", "n")
  expand(template).each do |name|
    prototypes = own_prototypes(entry.prototypes, written)
    abort("No prototype of '#{template}'") if prototypes.empty?

    # Some tables write "atom_add ("
    prototypes = prototypes.gsub(/#{Regexp.escape(written)}\s*\(/, "#{name}(")
    entries[name] << Entry.new(prototypes, entry.description, entry.anchor)
  end
end

def anchor_of(block)
  block = block.parent until block.context == :section
  block.id
end

def function_table?(table)
  # Some headings are bold
  head = table.rows.head.first&.map { |cell| plain(cell.text) }
  head && head[0].include?("Function") && head[1] == "Description"
end

# Rows of the "Function | Description" tables. \c listed records the names of each block.
def add_tables(document, entries, listed)
  document.find_by(context: :table).each do |table|
    next unless function_table?(table)

    table.rows.body.each do |name_cell, description_cell|
      listings = cell_blocks(name_cell).select { |block| block.context == :listing }.map(&:source)
      unless listings.empty?
        listed[table] += add_prototypes(entries, listings.flat_map { |source| listed_prototypes(source.delete(";")) },
                                        cell_description(description_cell), anchor_of(table))
        next
      end

      html = cell_html(name_cell)
      names = html.scan(%r{<strong>((?:\w|\{|\}|<em>\w+</em>|&lt;\w+&gt;)+)</strong>\s*\(}).flatten.uniq
      next if names.empty?

      entry = Entry.new(table_prototypes(html), cell_description(description_cell), anchor_of(table))
      names.map { |name| plain(name.gsub(%r{<em>(\w+)</em>}, '&lt;\1&gt;')) }
           .each { |template| listed[table] += add_entry(entries, template, entry) }
    end
  end
end

# The names and the text of the prototypes of a code block that only declares functions
def listed_prototypes(source)
  # Examples, pseudo code and macros without parameters are listed in the same way
  return [] if source.gsub(%r{//[^\n]*}, "").match?(/[;{=]|^\s*#(?!define\s+\w+\()/)

  # A line with a comment after it explains an equivalence, rather than declaring
  source = source.gsub(%r{^.*\)[ \t]*//.*$}, "")

  prototypes = []
  comment = []
  statement = []
  source.gsub(WORD_JOINER, "").each_line(chomp: true) do |line|
    if line.strip.start_with?("//")
      comment.clear unless statement.empty?
      comment << line.strip
    elsif !line.strip.empty?
      statement << line.strip
      code = statement.join(" ").gsub(/\(\s+/, "(")
      next unless code.count("(").positive? && code.count("(") == code.count(")")

      name = code[/\b(\w+)\s*\(/, 1]
      prototypes << [name, comment.dup, code] if name && !name.start_with?("__")
      statement = []
    else
      comment = []
    end
  end
  prototypes
end

# An entry for every function, with its own prototypes. Returns the names.
def add_prototypes(entries, prototypes, text, anchor)
  prototypes.group_by(&:first).flat_map do |name, of_name|
    lines = of_name.chunk_while { |a, b| a[1] == b[1] }.flat_map { |group| group.first[1] + group.map(&:last) }
    add_entry(entries, name, Entry.new(lines.join("\n"), text, anchor))
  end
end

# Whether the code is part of a sentence, rather than a list of prototypes with their types
def part_of_text?(source)
  listed_prototypes(source).all? { |name, _, code| code.start_with?(name) }
end

# The text of blocks in their order, without subsections and what lists the functions
def text_of(blocks)
  blocks.flat_map do |block|
    case block.context
    when :section then []
    when :listing then part_of_text?(block.source) ? block_paragraphs(block) : []
    when :table then function_table?(block) ? [] : block_paragraphs(block)
    when :open, :example, :sidebar, :preamble then text_of(block.blocks)
    else block_paragraphs(block)
    end
  end
end

# Functions such as the atomic ones are listed as code, followed by the text about them
def add_listings(document, entries, listed)
  document.find_by(context: :section).each do |section|
    listings = section.find_by(context: :listing).select { |block| anchor_of(block) == section.id }
    found = listings.to_h { |listing| [listing, listed_prototypes(listing.source)] }
    prototypes = found.values.flatten(1)
    next if prototypes.empty?

    add_prototypes(entries, prototypes, text_of(section.blocks), section.id)
    found.each { |listing, of_listing| listed[listing] += of_listing.flat_map { |name, *| expand(name) }.uniq }
  end
end

def add_prose(document, entries)
  PROSE_ONLY.each do |id, (name, prototype)|
    section = document.find_by(context: :section).find { |s| s.id == id }
    abort("No section '#{id}' in the specification") unless section

    entries[name] << Entry.new(prototype, text_of(section.blocks), id)
  end
end

# Lines of prototypes, without repeating them or keeping the notes that are left with none
def merge_prototypes(all)
  seen = Set.new
  lines = all.flat_map { |entry| entry.prototypes.split("\n") }
  lines = lines.select { |line| line.start_with?("//") || seen.add?(line) }
  notes_of_nothing = lines.reverse.take_while { |line| line.start_with?("//") }
  lines[0...(lines.size - notes_of_nothing.size)].join("\n")
end

# Rows of different types often say the same. What introduces a list or an example stays
# with it.
def units(paragraphs)
  paragraphs.chunk_while { |a, b| a.end_with?(":") || b.start_with?("- ") }.to_a
end

def merge_paragraphs(texts)
  texts.flat_map { |text| units(text) }.uniq.flatten
end

# A function may be in several places, such as with and without a sampler
def merge(all)
  description = merge_paragraphs(all.map(&:description))
  Entry.new(merge_prototypes(all), description.join("\n\n"), all.first.anchor, "")
end

# The blocks of a page in their order, without the blocks that only group them
def flatten_page(blocks)
  blocks.flat_map do |block|
    case block.context
    when :section then []
    when :open, :example, :sidebar, :preamble then flatten_page(block.blocks)
    else [block]
    end
  end
end

# What a page says before its first table is about all of its functions, what it says
# before another table is about the functions of that one, and what it says at the end is
# about those of the last one. Returns the names of each table with their texts.
def page_parts(page, listed)
  tables = []
  text = []
  flatten_page(page.blocks).each do |block|
    if listed.key?(block)
      tables << [listed[block], text]
      text = []
    else
      text.concat(text_of([block]))
    end
  end
  return [] if tables.empty?

  common = tables.first[1]
  parts = tables.each_with_index.map { |(names, own), i| [names, i.zero? ? [own] : [common, own]] }
  parts.last[1] << text
  parts
end

def without_announcements(paragraph)
  sentences = paragraph.split(/(?<=[.:])\s+(?=[A-Z])/)
  kept = sentences.grep_v(TABLE_ANNOUNCEMENTS)
  # Lines of a table or an example stay as they are
  kept.size == sentences.size ? paragraph : kept.join(" ")
end

# The reference pages are blocks about a group of functions, with their tables inside
def add_notes(document, names, listed)
  notes = Hash.new { |hash, name| hash[name] = [] }
  pages = document.find_by(context: :open).select { |block| block.attr("refpage") }
  pages.each do |page|
    page_parts(page, listed).each do |of_table, texts|
      of_table.each { |name| notes[name].concat(texts) }
    end
  end
  notes.each do |name, texts|
    entry = names[name]
    # Functions that are listed as code have the text of their section as the description
    added = units(texts.uniq.flatten) - units(entry.description.split("\n\n"))
    kept = added.flatten.map { |paragraph| without_announcements(paragraph) }.reject(&:empty?)
    names[name] = Entry.new(entry.prototypes, entry.description, entry.anchor, kept.join("\n\n"))
  end
end

def literal(text)
  return '""' if text.empty?

  escaped = text.b.each_byte.map do |byte|
    case byte
    when 0x0A then "\\n"
    when 0x22, 0x5C then "\\#{byte.chr}"
    when 0x20..0x7E then byte.chr
    else format("\\%03o", byte)
    end
  end
  escaped.each_slice(LITERAL_CHUNK).map { |chunk| "\"#{chunk.join}\"" }.join("\n     ")
end

def table_source(names, version)
  docs = names.values.uniq
  texts = docs.flat_map { |entry| [entry.description, entry.notes] }.uniq
  index = docs.each_with_index.to_h
  lines = [
    "// Generated by spec/generate.rb from #{version}. Do not edit.",
    "// Text of the OpenCL C specification, Copyright The Khronos Group, licensed under CC BY 4.0:",
    "// https://creativecommons.org/licenses/by/4.0/",
    "",
    "// Descriptions and notes, which functions share",
    "constexpr std::string_view specTexts[] = {"
  ]
  texts.each { |text| lines << "    #{literal(text)}," }
  lines << "};"
  lines << ""
  lines << "constexpr SpecEntry specEntries[] = {"
  docs.each do |entry|
    fields = [literal(entry.prototypes), "specTexts[#{texts.index(entry.description)}]",
              literal(entry.anchor), "specTexts[#{texts.index(entry.notes)}]"]
    lines << "    {#{fields.join(",\n     ")}},"
  end
  lines << "};"
  lines << ""
  lines << "// Sorted by name"
  lines << "constexpr SpecName specNames[] = {"
  names.keys.sort.each { |name| lines << "    {\"#{name}\", #{index[names[name]]}}," }
  lines << "};"
  lines.join("\n") + "\n"
end

root, output = ARGV
abort("Usage: generate.rb <spec sources> <output>") unless root && output

found = Hash.new { |hash, name| hash[name] = [] }
names = {}
Dir.mktmpdir do |generated|
  document = load_spec(File.expand_path(root), generated)
  listed = Hash.new { |hash, block| hash[block] = [] }.compare_by_identity
  add_tables(document, found, listed)
  add_listings(document, found, listed)
  add_prose(document, found)
  names = found.transform_values { |all| merge(all) }
  add_notes(document, names, listed)
end
abort("Only #{names.size} functions found, the specification may be laid out differently") if names.size < MINIMUM_NAMES

File.write(output, table_source(names, File.basename(File.expand_path(root))))
puts "#{names.size} functions of the OpenCL C specification"
