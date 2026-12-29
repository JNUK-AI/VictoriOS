DOC := victorios-handbook
TEX := $(DOC).tex
PDF := $(DOC).pdf

.PHONY: pdf clean

pdf: $(TEX)
	@if command -v latexmk >/dev/null 2>&1; then \
		latexmk -pdf -interaction=nonstopmode -halt-on-error $(TEX); \
	elif command -v tectonic >/dev/null 2>&1; then \
		tectonic $(TEX); \
	elif command -v pdflatex >/dev/null 2>&1; then \
		pdflatex -interaction=nonstopmode -halt-on-error $(TEX) && \
		pdflatex -interaction=nonstopmode -halt-on-error $(TEX); \
	else \
		echo "Error: install latexmk, tectonic, or pdflatex to build $(PDF)." >&2; \
		exit 1; \
	fi

clean:
	rm -f $(DOC).aux $(DOC).log $(DOC).out $(DOC).toc $(DOC).lof $(DOC).lot \
	      $(DOC).fls $(DOC).fdb_latexmk $(DOC).synctex.gz $(PDF)
