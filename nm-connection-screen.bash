# bash completion for nm-connection-screen

_nm-connection-screen()
{
	local cur prev words cword
	_init_completion || return

	if [[ $cur == -* ]]; then
		COMPREPLY=($(compgen -W '--fullscreen --group --verbose --quiet --help --version -f -g -v -q -h' -- "$cur"))
		return
	fi
	case $prev in
	-g|--group)
		COMPREPLY=($(compgen -W 'all wireless wifi wired ethernet vpn bridge bluetooth other favorites frequent history ungrouped' -- "$cur"))
		return
		;;
	esac
}

complete -F _nm-connection-screen nm-connection-screen
