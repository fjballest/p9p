# asymtags.awk - render the tree of asym tags (see asym(1)).
# Input: the open keys (file openf), then the tags as
# line, kind, name, scope, file, separated by tabs.
# Output: the window body; keys go to keysf, one per body
# line, as "key addr". With all=1, it prints just the keys
# of nodes with children.
BEGIN {
	FS = "\t"
}
FILENAME == openf {
	open[$0] = 1
	next
}
{
	n++
	L[n] = $1
	K[n] = $2
	N[n] = $3
	S[n] = $4
	F[n] = $5
	if(!($5 in fseen)){
		fseen[$5] = 1
		files[++nf] = $5
	}
	sep = index($4, "::") ? "::" : "."
	full = $4 == "" ? $3 : $4 sep $3
	if(!(($5, full) in byname))
		byname[$5, full] = n
}
function key(i){
	return F[i] ":" L[i] ":" N[i]
}
function add(p, c){
	nk[p]++
	kid[p, nk[p]] = c
}
function show(p, d,    i, c, k, t, j){
	for(i = 1; i <= nk[p]; i++){
		c = kid[p, i]
		k = key(c)
		if(all){
			if(nk[k] > 0)
				print k
		}else{
			t = ""
			for(j = 0; j < d; j++)
				t = t "\t"
			if(nk[k] == 0)
				t = t "  "
			else if(k in open)
				t = t "▾ "
			else
				t = t "▸ "
			print t K[c] " " N[c]
			print k " " F[c] ":" L[c] >keysf
		}
		if(nk[k] > 0 && (all || k in open))
			show(k, d+1)
	}
}
END {
	for(i = 1; i <= n; i++){
		p = "F:" F[i]
		if(S[i] != "" && ((F[i], S[i]) in byname))
			p = key(byname[F[i], S[i]])
		add(p, i)
	}
	# files, sorted
	for(i = 2; i <= nf; i++)
		for(j = i; j > 1 && files[j-1] > files[j]; j--){
			t = files[j]
			files[j] = files[j-1]
			files[j-1] = t
		}
	for(i = 1; i <= nf; i++){
		k = "F:" files[i]
		if(all){
			print k
		}else{
			print (k in open ? "▾ " : "▸ ") files[i]
			print k " " files[i] >keysf
		}
		if(all || k in open)
			show(k, 1)
	}
}
