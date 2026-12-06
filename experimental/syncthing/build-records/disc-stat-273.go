package main
import("fmt";"os")
func main(){for _,f:=range os.Args[1:]{v,e:=os.Lstat(f);if e!=nil{os.Exit(1)};fmt.Printf("%d %d.%09d %o\n",v.Size(),v.ModTime().Unix(),v.ModTime().Nanosecond(),v.Mode().Perm())}}
